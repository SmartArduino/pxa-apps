// SPDX-License-Identifier: MIT
// Native guest-cpp test. Include sdk/testing and sdk/guest-cpp/include and
// link sdk/guest-cpp/src/runtime.cpp with PXA_COROUTINE_SLOT_BYTES=4096.
#include <pxa_control_capture.h>
#include "../async_save.hpp"
#include "../save.hpp"
#include <cassert>
#include <cstdio>

using namespace pxa;
static constexpr uint64_t session=0x1200000002ULL;
static uint64_t token;
static unsigned opcode,chunk,commits,aborts;
static size_t offset;
static iron::Save snapshot;
static auto bytes=std::as_bytes(std::span{&snapshot,1});
enum Scenario { Success, Short, CommitError, Unsupported };
static Scenario scenario;
static bool finished;
extern "C" int32_t pxa_io(uint64_t,uint32_t,uint8_t*,uint32_t){assert(false);return -1;}
extern "C" int32_t pxa_test_control(const uint8_t *data,uint32_t n) {
    auto p=reinterpret_cast<const std::byte *>(data);
    assert(wire::get16(p)==5 && !token);
    opcode=wire::get16(p+2);
    token=wire::get64(p+4);
    assert(token && n==20+wire::get32(p+12));
    p+=20;
    if(opcode==20) {
        assert(n==36+13+16);
        assert(wire::get16(p)==13 && wire::get16(p+2)==16 && wire::get32(p+4)==0);
        assert(wire::get64(p+8)==bytes.size());
        assert(!std::memcmp(p+16,"iron-dawn.tmpiron-dawn-1.save",29));
    } else {
        assert(wire::get64(p)==session);
        if(opcode==21) {
            chunk=n-28;
            assert(chunk && chunk<=2048 && offset+chunk<=bytes.size());
            assert(!std::memcmp(p+8,bytes.data()+offset,chunk));
            offset+=chunk;
        } else if(opcode==22) {
            assert(offset==bytes.size() && n==28);
            ++commits;
        } else {
            assert(opcode==23 && n==28);
            ++aborts;
        }
    }
    return 0;
}
struct App {
    iron::AsyncSave writer;
    Task<void> exercise(Context &ctx) {
        auto result=co_await writer.publish(ctx,"iron-dawn-1.save",bytes);
        if(scenario==Unsupported) {
            assert(result && !*result && !writer.available);
            auto again=co_await writer.publish(ctx,"iron-dawn-1.save",bytes);
            assert(again && !*again && !token);
        } else if(scenario==Success)assert(result && *result);
        else assert(!result);
        finished=true;
        co_return Result<void>{};
    }
    Result<void> on_start(Context&ctx){return ctx.tasks().start(exercise(ctx));}
};
PXA_APPLICATION(App)
int main() {
    snapshot.world.init(0);
    snapshot.checksum=iron::checksum(snapshot);
    for(auto s:{Success,Short,CommitError,Unsupported}) {
        scenario=s;
        finished=false;
        offset=aborts=commits=0;
        assert(!pxa_app_start(nullptr,0));
        for(unsigned i=0;!finished && i<24;i++) {
            assert(token);
            std::array<std::byte,32> e{};
            wire::put16(e.data(),5);wire::put16(e.data()+2,opcode);
            wire::put64(e.data()+4,token); token=0;
            unsigned n=4;
            if(opcode==20 && s==Unsupported)wire::put32(e.data()+20,uint32_t(-3));
            else if(opcode==20){n=12;wire::put64(e.data()+24,session);}
            else if(opcode==21){n=8;wire::put32(e.data()+24,chunk-(s==Short));}
            else if(opcode==22 && s==CommitError)wire::put32(e.data()+20,uint32_t(-10));
            wire::put32(e.data()+12,n);
            assert(pxa_app_on_event(reinterpret_cast<uint8_t*>(e.data()),20+n)==1);
        }
        assert(finished && !token);
        assert(commits==unsigned(s==Success||s==CommitError));
        assert(aborts==unsigned(s==Short||s==CommitError));
        pxa_app_stop(0);
    }
    puts("PASS: async save snapshot, backpressure, short write, commit failure, legacy fallback");
}
