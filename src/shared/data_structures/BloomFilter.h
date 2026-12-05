#pragma once

#include "shared/data_structures/BitArray.h"

#include <cstdint>
#include <string_view>

class BloomFilter {
public:
    BloomFilter(std::size_t expectedElements, double falsePositiveRate, std::uint32_t seed = 0);

    void add(std::string_view key);
    bool mightContain(std::string_view key) const;
    void clear();
    std::size_t bitCount() const;
    std::size_t hashCount() const;

private:
    BitArray bits_;
    std::size_t hashCount_;
    std::uint32_t seed_;
};
