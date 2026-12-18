// SPDX-License-Identifier: MIT
#pragma once
#include <pxa/app.hpp>
#include <algorithm>
#include <cstring>

namespace iron {
// FS 0.6 atomic-write sessions. Keep one packet in the app, never one
// per chunk in the coroutine pool. A new snapshot waits for the commit.
struct AsyncSave {
    static constexpr uint16_t service=5, begin=20, write=21, commit=22, abort=23;
    static constexpr std::string_view temporary="iron-dawn.tmp";
    static constexpr size_t chunk=2048;
    std::array<std::byte,8+chunk> packet{};
    bool available=true;

    // A false result selects the legacy file path only before a session
    // has started. A failed write/commit must not advance the save bank.
    pxa::Task<bool> publish(pxa::Context &ctx, std::string_view dest,
                            std::span<const std::byte> bytes) {
        if(!available)co_return false;
        using namespace pxa;
        const auto length=16+temporary.size()+dest.size();
        if(dest.empty()||length>packet.size())co_return std::unexpected(Error::invalid_argument);
        auto data=packet.data();
        wire::put16(data,temporary.size());
        wire::put16(data+2,dest.size());
        wire::put32(data+4,0);
        wire::put64(data+8,bytes.size());
        std::memcpy(data+16,temporary.data(),temporary.size());
        std::memcpy(data+16+temporary.size(),dest.data(),dest.size());
        auto reply=co_await ctx.request(service,begin,{data,length});
        auto result=reply ? wire::result_body(reply->payload) :
            Result<std::span<const std::byte>>(std::unexpected(reply.error()));
        if(!result) {
            if(result.error()==Error::unsupported){available=false;co_return false;}
            co_return std::unexpected(result.error());
        }
        if(result->size()!=8)co_return std::unexpected(Error::protocol_error);
        const auto session=wire::get64(result->data());
        if(!(session>>32)||!uint32_t(session))co_return std::unexpected(Error::protocol_error);
        wire::put64(data,session);
        while(!bytes.empty()) {
            const size_t n=std::min(bytes.size(),chunk);
            std::memcpy(data+8,bytes.data(),n);
            auto ack=co_await ctx.request(service,write,{data,8+n});
            auto body=ack ? wire::result_body(ack->payload) :
                Result<std::span<const std::byte>>(std::unexpected(ack.error()));
            if(!body||body->size()!=4||wire::get32(body->data())!=n) {
                auto failure=body ? Error::protocol_error : body.error();
                (void)co_await ctx.request(service,abort,{data,8});
                co_return std::unexpected(failure);
            }
            bytes=bytes.subspan(n);
        }
        auto done=co_await ctx.request(service,commit,{data,8});
        auto body=done ? wire::result_body(done->payload) :
            Result<std::span<const std::byte>>(std::unexpected(done.error()));
        if(!body||!body->empty()) {
            auto failure=body ? Error::protocol_error : body.error();
            (void)co_await ctx.request(service,abort,{data,8});
            co_return std::unexpected(failure);
        }
        co_return true;
    }
};
}
