#include "shared/hashing/HashFunction.h"

namespace {
const std::uint64_t BASE1 = 31;
const std::uint64_t BASE2 = 131;
const std::uint64_t PRIME1 = 1000000007;
const std::uint64_t PRIME2 = 1000000009;
}

HashFunction::Result HashFunction::hash(std::string_view key, std::uint32_t seed)
{
    std::uint64_t h1 = seed % PRIME1;
    std::uint64_t h2 = seed % PRIME2;
    for (unsigned char byte : key) {
        h1 = (h1 * BASE1 + byte + 1) % PRIME1;
        h2 = (h2 * BASE2 + byte + 1) % PRIME2;
    }
    return {h1, h2};
}
