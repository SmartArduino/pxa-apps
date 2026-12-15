#pragma once
#include "duel_wire.hpp"
#include "lobby.hpp"
#include <pxa/lan.hpp>
#include <optional>

namespace pxa { class Context; }

namespace sky {

class DuelLink {
public:
    Lobby lobby;
    DuelControls remote;
    DuelState received;
    Airframe remote_type=Airframe::patrol;
    bool host=false, has_snapshot=false, has_controls=false;

    pxa::Task<void> open(pxa::Context&,bool hosting,Airframe airframe,
                         std::uint32_t nonce,bool discovery);
    bool join(LocalAddress target);
    void leave();
    void poll(std::uint32_t clock);
    void send_controls(DuelControls local);
    void send_state(const DuelState& state);
    bool waiting() const;
    bool linked() const { return lobby.stage==LinkStage::connected; }

private:
    pxa::Context* context=nullptr;
    std::optional<pxa::Permission> grant,discovery_grant,closing_grant;
    std::optional<pxa::DatagramSocket> socket,closing;
    std::optional<pxa::ServiceAdvertisement> advertisement;
    std::optional<pxa::ServiceBrowser> browser;
    std::array<std::byte,duel_wire::limit+24> rx{},tx{};
    pxa::NetworkEndpoint peer{};
    Airframe selected=Airframe::patrol;
    std::uint32_t nonce=0,peer_nonce=0,token=0,tick=0,last_packet=0,last_send=0,opened=0;
    std::uint32_t incoming=0,outgoing=0,close_at=0;
    unsigned generation=0;
    bool busy=false;

    void log(const char* text);
    void fail(const char* message,const char* event);
    void send(const duel_wire::Writer& packet);
    void receive(std::span<const std::byte> packet,const pxa::NetworkEndpoint& from);
    void discover();
    void welcome();
};

} // namespace sky
