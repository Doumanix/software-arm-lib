//-----------------------------------------------------------------------------
// MurmurHash3 was written by Austin Appleby, and is placed in the public
// domain. The author hereby disclaims copyright to this source code.
//
// Copyright (c) 2026 Doumanix <doumanix@gmx.de>

// origin https://github.com/aappleby/smhasher

#include "sblib/murmur_hash_3.h"


uint32_t rotl32(const uint32_t x, const int8_t r)
{
    return (x << r) | (x >> (32 - r));
}

//-----------------------------------------------------------------------------
// Block read - if your platform needs to do endian-swapping or can only
// handle aligned reads, do the conversion here
// Reads byte by byte in little endian order, the Cortex-M0 faults on unaligned word accesses.

uint32_t getblock32(const uint8_t* p, const int32_t i)
{
    const uint8_t* block = p + i * 4;
    return block[0] | (block[1] << 8) | (block[2] << 16) | (static_cast<uint32_t>(block[3]) << 24);
}

//-----------------------------------------------------------------------------
// Finalization mix - force all bits of a hash block to avalanche

uint32_t fmix32(uint32_t h)
{
    h ^= h >> 16;
    h *= 0x85ebca6b;
    h ^= h >> 13;
    h *= 0xc2b2ae35;
    h ^= h >> 16;
    return h;
}

void murmurHash3_x86_32(const void * key, const uint32_t len, const uint32_t seed, void * out)
{
    const auto data = static_cast<const uint8_t*>(key);
    const int32_t nBlocks = len / 4;

    uint32_t h1 = seed;

    constexpr uint32_t c1 = 0xcc9e2d51;
    constexpr uint32_t c2 = 0x1b873593;

    //----------
    // body

    const auto blocks = data + nBlocks * 4;

    for (int32_t i = -nBlocks; i; i++)
    {
        uint32_t k1 = getblock32(blocks, i);

        k1 *= c1;
        k1 = rotl32(k1, 15);
        k1 *= c2;

        h1 ^= k1;
        h1 = rotl32(h1, 13);
        h1 = h1 * 5 + 0xe6546b64;
    }

    //----------
    // tail

    const auto tail = (const uint8_t*)(data + nBlocks * 4);

    uint32_t k1 = 0;

    switch(len & 3)
    {
        case 3: k1 ^= tail[2] << 16;
                [[fallthrough]];
        case 2: k1 ^= tail[1] << 8;
                [[fallthrough]];
        case 1: k1 ^= tail[0];
              k1 *= c1;
              k1 = rotl32(k1, 15);
              k1 *= c2;
              h1 ^= k1;
              [[fallthrough]];
        default:
            ;
    }

    //----------
    // finalization

    h1 ^= len;

    h1 = fmix32(h1);

    // little endian byte by byte, out may be unaligned
    const auto outBytes = static_cast<uint8_t*>(out);
    outBytes[0] = static_cast<uint8_t>(h1);
    outBytes[1] = static_cast<uint8_t>(h1 >> 8);
    outBytes[2] = static_cast<uint8_t>(h1 >> 16);
    outBytes[3] = static_cast<uint8_t>(h1 >> 24);
}
