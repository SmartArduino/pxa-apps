#pragma once
#include "../district.hpp"
#include <cassert>
#include <cstdio>
#include <filesystem>

namespace districtTest {
inline auto binary() {
    return std::filesystem::path(__FILE__).parent_path().parent_path() / tide::DistrictStream::path;
}
inline bool read(tide::DistrictStream &stream, unsigned limit = 4064) {
    auto job = stream.request();
    if (job.data.empty())
        return false;
    static auto *file = std::fopen(binary().c_str(), "rb");
    assert(file && !std::fseek(file, job.offset, SEEK_SET));
    unsigned n = std::min<unsigned>(job.data.size(), limit);
    assert(std::fread(job.data.data(), 1, n, file) == n);
    assert(stream.complete(n, tide::districtFileBytes));
    return true;
}
inline void drain(tide::DistrictStream &stream) {
    unsigned i = 0;
    while (read(stream))
        assert(++i < 500);
}
} // namespace districtTest
