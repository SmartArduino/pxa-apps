#include "link.hpp"
#include <pxa/app.hpp>
#include <cstdio>

namespace sky {
namespace {

using duel_wire::Kind;
constexpr std::string_view service="_skybreak-v2._udp";
constexpr std::array<std::byte,4> discovery_note{
    std::byte{3},std::byte{'v'},std::byte{'='},std::byte{'2'}
};

LocalAddress ipv4(const pxa::NetworkEndpoint& e) {
    return {std::to_integer<std::uint8_t>(e.address[0]),std::to_integer<std::uint8_t>(e.address[1]),
            std::to_integer<std::uint8_t>(e.address[2]),std::to_integer<std::uint8_t>(e.address[3])};
}

bool same(const pxa::NetworkEndpoint& a,const pxa::NetworkEndpoint& b) {
    return a.family==b.family && a.port==b.port && a.scope==b.scope && a.address==b.address;
}

} // namespace

void DuelLink::log(const char* text) {
    if (context) (void)context->log().write(pxa::LogLevel::info,text);
}

void DuelLink::leave() {
    ++generation;
    if (linked() && socket && grant && !closing) {
        const duel_wire::Writer packet(Kind::leave,token);
        (void)socket->send_to(peer,packet.packet(),tx);
        closing.emplace(std::move(*socket));
        closing_grant.emplace(std::move(*grant));
        close_at=tick;
    }
    browser.reset(); advertisement.reset();
    socket.reset(); discovery_grant.reset(); grant.reset();
    lobby={};
    remote={};
    has_snapshot=has_controls=false;
    token=peer_nonce=0;
}

void DuelLink::fail(const char* message,const char* event) {
    log(event);
    leave();
    lobby.stage=LinkStage::error;
    lobby.message=message;
}

pxa::Task<void> DuelLink::open(pxa::Context& ctx,bool hosting,Airframe type,
                               std::uint32_t seed,bool discovery) {
    if (busy) co_return pxa::Result<void>{};
    leave();
    context=&ctx;
    lobby.stage=LinkStage::opening;
    lobby.message="正在连接网络";
    lobby.typing=!hosting && !discovery;
    const unsigned opening=generation;
    busy=true;
    struct Cleanup { bool& busy; ~Cleanup(){busy=false;} } cleanup{busy};
    while (closing && opening==generation) {
        if (!co_await ctx.clock().yield()) break;
    }
    if (opening!=generation) co_return pxa::Result<void>{};
    const auto caps=co_await ctx.network().capabilities();
    if (opening!=generation) co_return pxa::Result<void>{};
    if (!caps || !caps->datagrams() || !caps->ipv4() || caps->max_datagram_bytes<duel_wire::limit) {
        fail("此宿主暂不支持局域网","LAN unsupported");
        co_return pxa::Result<void>{};
    }
    auto permission=co_await ctx.permissions().acquire("net.datagram","local-network");
    if (opening!=generation) co_return pxa::Result<void>{};
    if (!permission) {
        fail("需要局域网通信权限","LAN permission denied");
        co_return pxa::Result<void>{};
    }
    grant.emplace(std::move(*permission));
    pxa::NetworkOptions options;
    options.bind.port=hosting ? duel_wire::port : 0;
    options.buffer_bytes=8192;
    options.max_items=8;
    auto bound=co_await ctx.network().bind_datagram(*grant,options);
    if (opening!=generation) co_return pxa::Result<void>{};
    if (!bound) {
        fail("网络不可用或房间端口占用","LAN bind failed");
        co_return pxa::Result<void>{};
    }
    socket.emplace(std::move(*bound));
    host=hosting;
    selected=type;
    nonce=seed ? seed : 1;
    incoming=outgoing=last_send=0;
    const auto endpoint=socket->local_endpoint();
    if (endpoint) lobby.local=ipv4(*endpoint);
    lobby.stage=hosting ? LinkStage::hosting : LinkStage::browsing;
    lobby.message=hosting ? "等待对手加入" : discovery ? "正在搜索同网房间" : "输入房主的 IP";
    log(hosting ? "LAN hosting" : "LAN browsing");

    if (discovery && caps->discovery()) {
        auto grant_for_names=co_await ctx.permissions().acquire("net.discovery","local-network");
        if (opening!=generation) co_return pxa::Result<void>{};
        if (grant_for_names && socket && !linked()) {
            discovery_grant.emplace(std::move(*grant_for_names));
            pxa::NetworkOptions names;
            names.max_items=4;
            if (hosting && endpoint) {
                char name[31];
                std::snprintf(name,sizeof name,"Skybreak-%08x",unsigned(nonce));
                auto resource=co_await ctx.network().advertise(service,name,*endpoint,discovery_note,*discovery_grant,names);
                if (opening!=generation) co_return pxa::Result<void>{};
                if (resource && !linked()) {
                    advertisement.emplace(std::move(*resource));
                    log("LAN advertised");
                }
            } else if (!hosting) {
                auto resource=co_await ctx.network().browse(service,*discovery_grant,names);
                if (opening!=generation) co_return pxa::Result<void>{};
                if (resource && lobby.stage==LinkStage::browsing) browser.emplace(std::move(*resource));
            }
        }
    }
    if (lobby.stage==LinkStage::browsing && !browser && discovery) lobby.message="可输入房主 IP 加入";
    co_return pxa::Result<void>{};
}

bool DuelLink::join(LocalAddress address) {
    if (!socket || host || lobby.stage!=LinkStage::browsing) return false;
    peer=pxa::NetworkEndpoint::ipv4(address[0],address[1],address[2],address[3],duel_wire::port);
    lobby.typing=false;
    lobby.stage=LinkStage::joining;
    lobby.message="正在加入房间";
    opened=tick;
    last_send=tick-250;
    log("LAN joining");
    return true;
}

void DuelLink::send(const duel_wire::Writer& packet) {
    if (!socket) return;
    const auto result=socket->send_to(peer,packet.packet(),tx);
    if (!result && result.error()!=pxa::Error::would_block)
        fail("网络连接不可用","LAN send failed");
}

void DuelLink::welcome() {
    duel_wire::Writer packet(Kind::welcome,peer_nonce);
    packet.word(token);
    send(packet);
}

void DuelLink::receive(std::span<const std::byte> bytes,const pxa::NetworkEndpoint& from) {
    duel_wire::Reader reader{bytes};
    duel_wire::Header h{};
    if (!duel_wire::header(reader,h)) return;
    if (h.kind==Kind::hello && host &&
        (lobby.stage==LinkStage::hosting || (linked() && same(peer,from) && h.token==peer_nonce))) {
        const unsigned airframe=reader.byte();
        if (!reader.done() || airframe>=unsigned(Airframe::count)) return;
        if (!linked()) {
            peer=from;
            peer_nonce=h.token;
            token=hash(nonce,peer_nonce)|1u;
            remote_type=Airframe(airframe);
            opened=last_packet=tick;
            lobby.stage=LinkStage::connected;
            advertisement.reset();
            log("LAN peer joined");
        }
        welcome();
        return;
    }
    if (!same(peer,from)) return;
    if (h.kind==Kind::welcome && !host && lobby.stage==LinkStage::joining && h.token==nonce) {
        const auto received_token=reader.word();
        if (!reader.done() || !received_token) return;
        token=received_token;
        opened=last_packet=tick;
        lobby.stage=LinkStage::connected;
        browser.reset();
        log("LAN welcome");
        return;
    }
    if (!linked() || h.token!=token) return;
    if (h.kind==Kind::leave && reader.done()) {
        fail("对手已离开房间","LAN peer left");
        return;
    }
    if (!duel_wire::newer(h.sequence,incoming)) return;
    if (host && h.kind==Kind::input) {
        DuelControls next;
        if (!duel_wire::controls(reader,next)) return;
        remote=next;
        has_controls=true;
    } else if (!host && h.kind==Kind::state) {
        if (!duel_wire::state(reader,received)) return;
        has_snapshot=true;
    } else return;
    incoming=h.sequence;
    last_packet=tick;
}

void DuelLink::discover() {
    if (!browser || lobby.stage!=LinkStage::browsing) return;
    for (unsigned i=0;i<5;++i) {
        const auto size=browser->read(rx);
        if (!size) break;
        if (*size<32 || *size>rx.size()) continue;
        const unsigned change=std::to_integer<unsigned>(rx[0]);
        if (change<1 || change>3) continue;
        const auto e=pxa::NetworkEndpoint::decode(std::span(rx).subspan(8,24));
        if (!e || e->family!=4 || e->port!=duel_wire::port) continue;
        const auto address=ipv4(*e);
        if (!address[0]) continue;
        unsigned index=0;
        while (index<lobby.room_count && lobby.rooms[index]!=address) ++index;
        if (change==3) {
            if (index<lobby.room_count) {
                for (unsigned row=index+1;row<lobby.room_count;++row) lobby.rooms[row-1]=lobby.rooms[row];
                --lobby.room_count;
            }
        } else if (index==lobby.room_count && index<lobby.rooms.size()) {
            lobby.rooms[lobby.room_count++]=address;
            log("LAN room discovered");
        }
    }
}

void DuelLink::poll(std::uint32_t clock) {
    tick=clock;
    if (closing) {
        const auto stats=closing->stats();
        if (!stats || !stats->send_queued_bytes || (tick-close_at)>220) {
            closing.reset();
            closing_grant.reset();
        }
    }
    if (!socket) return;
    for (unsigned i=0;i<12 && socket;++i) {
        const auto count=socket->read(rx);
        if (!count) {
            if (count.error()!=pxa::Error::would_block) fail("网络连接不可用","LAN receive failed");
            break;
        }
        if (*count<24 || *count>rx.size()) continue;
        const auto raw=std::span(rx).first(*count);
        const auto from=pxa::NetworkEndpoint::decode(raw);
        if (from && from->family==4) receive(raw.subspan(24),*from);
    }
    discover();
    if (linked() && tick-last_packet>6000) {
        fail("连接中断，请重新加入","LAN timeout");
        return;
    }
    if (lobby.stage!=LinkStage::joining) return;
    if (tick-opened>8000) {
        fail("加入超时，请检查地址","LAN join timeout");
    } else if (tick-last_send>=250) {
        last_send=tick;
        duel_wire::Writer packet(Kind::hello,nonce);
        packet.byte(unsigned(selected));
        send(packet);
    }
}

void DuelLink::send_controls(DuelControls local) {
    if (!linked() || host || tick-last_send<31) return;
    last_send=tick;
    local.waiting=waiting() && has_snapshot;
    duel_wire::Writer packet(Kind::input,token,++outgoing);
    duel_wire::controls(packet,local);
    send(packet);
}

void DuelLink::send_state(const DuelState& state) {
    if (!linked() || !host || tick-last_send<31) return;
    last_send=tick;
    duel_wire::Writer packet(Kind::state,token,++outgoing);
    duel_wire::state(packet,state);
    send(packet);
}

bool DuelLink::waiting() const {
    return linked() && (tick-last_packet>780 || (host ? !has_controls : !has_snapshot));
}

} // namespace sky
