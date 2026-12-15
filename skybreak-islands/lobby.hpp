#pragma once
#include <array>
#include <cstdint>
#include <string_view>

namespace sky {

enum class LinkStage { idle, opening, hosting, browsing, joining, connected, error };

using LocalAddress=std::array<std::uint8_t,4>;
inline bool parse_local_address(std::string_view text,LocalAddress& out) {
    LocalAddress address{};
    for (unsigned i=0;i<address.size();++i) {
        unsigned value=0,digits=0;
        while (!text.empty() && text.front()>='0' && text.front()<='9') {
            value=value*10u+unsigned(text.front()-'0');
            if (++digits>3 || value>255) return false;
            text.remove_prefix(1);
        }
        if (!digits) return false;
        address[i]=std::uint8_t(value);
        if (i+1<address.size()) {
            if (text.empty() || text.front()!='.') return false;
            text.remove_prefix(1);
        }
    }
    if (!text.empty() || address[0]==0 || address[0]>=224) return false;
    out=address;
    return true;
}

struct Lobby {
    LinkStage stage=LinkStage::idle;
    const char* message="";
    std::array<LocalAddress,3> rooms{};
    LocalAddress local{};
    unsigned room_count=0;
    bool typing=false,invalid=false;
    unsigned focus=0;
    std::array<char,16> address{};
    unsigned address_size=0;
};

} // namespace sky
