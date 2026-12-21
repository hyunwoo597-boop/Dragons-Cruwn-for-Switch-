// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <cstring>
#ifdef __SWITCH__
extern "C" int nx_odin_fast;
#endif
namespace OdinPerf {
inline bool Active() {
#ifdef __SWITCH__
    return nx_odin_fast != 0;
#else
    return false;
#endif
}

// The original 1024 probes are retained exactly, including their jitter.
// For power-of-two allocations the jitter modulus is a bit mask.
inline bool Gather(unsigned char* out, const unsigned char* data, std::uint64_t size) {
    if (size < 32768 || (size & (size-1))) return false;
    const std::uint64_t span=size-32, mask=(size>>10)-1;
    for (std::uint64_t i=1;i<1024;i++) {
        const auto jitter=((i*0x9E3779B97F4A7C15ull)>>40)&mask;
        const std::uint64_t offset=((span*i>>10)+jitter)&~std::uint64_t(15);
        std::memcpy(out+(i+1)*32,data+(offset<span ? offset : span),32);
    }
    return true;
}

// 1920 -> 1280 nearest centres: take pixels 0,2 of every three.
// Unaligned input is legal. Constant copy widths let ARM64 inline the copies.
template<unsigned Bytes>
inline void Row(unsigned char* dst, const unsigned char* src) {
    for (unsigned i=0;i<640;++i) {
        std::memcpy(dst,src,Bytes);
        std::memcpy(dst+Bytes,src+2*Bytes,Bytes);
        dst+=2*Bytes;
        src+=3*Bytes;
    }
}
inline void Reduce(unsigned char* dst, const unsigned char* src, unsigned bytes) {
    switch(bytes) {
    case 1: Row<1>(dst,src); break;
    case 2: Row<2>(dst,src); break;
    case 4: Row<4>(dst,src); break;
    case 8: Row<8>(dst,src); break;
    case 16: Row<16>(dst,src); break;
    default:
        for(unsigned x=0;x<1280;x++)
            std::memcpy(dst+x*bytes,src+((3*x+1)/2)*bytes,bytes);
    }
}
} // namespace OdinPerf
