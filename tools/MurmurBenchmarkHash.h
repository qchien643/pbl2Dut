#pragma once

#include "shared/hashing/HashFunction.h"
#include "MurmurHash3.h"

#include <limits>
#include <stdexcept>

// Benchmark reference only; the application uses Polynomial prime.
inline HashFunction::Result murmurHash(std::string_view key, std::uint32_t seed = 0)
{
    if (key.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
        throw std::length_error("MurmurHash3 key exceeds INT_MAX bytes");
    std::uint64_t output[2];
    MurmurHash3_x64_128(key.empty() ? "" : key.data(),
                      static_cast<int>(key.size()), seed, output);
    return {output[0], output[1]};
}
