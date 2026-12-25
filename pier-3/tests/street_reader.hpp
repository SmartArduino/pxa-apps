#pragma once
#include "../street_tiles.hpp"
#include <cassert>
#include <cstdio>
#include <filesystem>

namespace streetTest {
inline bool read(tide::StreetTiles &stream, unsigned limit = 4064) {
    auto job = stream.request();
    if (job.data.empty())
        return false;
    static auto path = std::filesystem::path(__FILE__).parent_path().parent_path() / stream.path;
    static auto *file = std::fopen(path.c_str(), "rb");
    assert(file && !std::fseek(file, job.offset, SEEK_SET));
    unsigned n = std::min<unsigned>(job.data.size(), limit);
    assert(std::fread(job.data.data(), 1, n, file) == n);
    assert(stream.complete(job, n, tide::streetFileBytes));
    return true;
}

inline void replay(pxa::game::Renderer &renderer, std::span<std::byte> scratch) {
    using namespace tide;
    static std::byte cache[StreetTiles::cacheBytes];
    auto &s = streetTiles;
    s.reset(true);
    assert(!s.expand(std::span(cache).subspan(1)) && s.expand(cache));
    s.touch(3, true);
    auto bad = s.request();
    std::fill(bad.data.begin(),bad.data.end(),std::byte{});
    assert(!s.complete(bad,bad.data.size(),streetFileBytes));
    s.reset(true);
    s.touch(3,true);
    assert(s.waiting() && read(s, 1));
    assert(!s.expand(cache));
    while (s.waiting()) assert(read(s, 251));
    assert(s.flush(renderer,scratch));
    unsigned bytes = s.stats.bytes;
    s.reset(true);
    s.touch(3,true);
    assert(!s.waiting() && s.request().data.empty());
    assert(s.flush(renderer,scratch) && s.stats.hits == 1 && s.stats.bytes == bytes);
    assert(s.sample(QUARTER,2304,0,Sampling::original(QUARTER)).shift == 0);
    s.reset(true);
    s.stats = {};
}

inline void exercise(pxa::game::Renderer &renderer, std::span<std::byte> scratch) {
    using namespace tide;
    auto &s = streetTiles;
    s.reset(false);
    assert(s.sample(FRONTAGE, 0, 0, Sampling::original(FRONTAGE)).shift == 1);
    assert(!s.waiting());
    s.reset(true);
    s.touch(0,true,8);
    s.touch(11,false,5000);
    s.touch(7,true,260);
    s.beginFrame();
    StreetTiles::Demand saved;
    saved.add(7,true,260);
    saved.add(7,false,10);
    s.replay(saved);
    s.touch(11,false,9000);
    s.touch(0,true,8);
    auto job = s.request();
    assert(job.offset==streetRecords[7].offset);
    s.reset(true);
    assert(s.complete(job, 0, 0) && !s.stats.errors);
    s.touch(0, true);
    job = s.request();
    std::fill(job.data.begin(), job.data.end(), std::byte{0});
    assert(!s.complete(job, job.data.size(), streetFileBytes));
    assert(s.stats.errors == 1);
    s.reset(true);
    for (int i = 0; i < 48; ++i) {
        auto material = i < 16 ? QUARTER : i < 32 ? WHARF : FRONTAGE;
        int u = (i % 4) * 768 + 24, v = ((i / 4) % 4) * 768 + 24;
        s.beginFrame();
        auto lookup = [&] { return s.sample(material, u, v, Sampling::original(material)); };
        assert(lookup().shift == 1);
        assert(streetTest::read(s, 17));
        assert(s.flush(renderer, scratch) && lookup().shift == 1);
        while (s.waiting())
            assert(streetTest::read(s, 509));
        assert(s.flush(renderer, scratch));
        auto sample = lookup();
        assert(sample.slot == s.atlas && !sample.shift);
        pxa::game::Vertex vertex{};
        vertex.u_q4 = u;
        vertex.v_q4 = v;
        sample.apply(&vertex, 1);
        assert(vertex.u_q4 >= 0 && vertex.u_q4 < 3072 && vertex.u_q4 % 768 == 24);
        assert(vertex.v_q4 >= 0 && vertex.v_q4 < 3072 && vertex.v_q4 % 768 == 24);
    }
    assert(s.stats.uploads == 48 && s.stats.evictions == 32);
    s.reset(true);
    s.stats = {};
}
} // namespace streetTest
