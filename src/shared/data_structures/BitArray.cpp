#include "shared/data_structures/BitArray.h"

#include <algorithm>
#include <stdexcept>

BitArray::BitArray(std::size_t bitCount) : bitCount_(bitCount)
{
    if (bitCount == 0) {
        throw std::invalid_argument("Bit count must be positive");
    }
    words_.resize((bitCount - 1) / 64 + 1, 0);
}

void BitArray::set(std::size_t index)
{
    if (index >= bitCount_) {
        throw std::out_of_range("Bit index out of range");
    }
    const std::size_t wordIndex = index / 64;
    const std::uint64_t bitMask = std::uint64_t{1} << (index % 64);
    words_.at(wordIndex) |= bitMask;
}

bool BitArray::get(std::size_t index) const
{
    if (index >= bitCount_) {
        throw std::out_of_range("Bit index out of range");
    }
    const std::size_t wordIndex = index / 64;
    const std::uint64_t bitMask = std::uint64_t{1} << (index % 64);
    return (words_.at(wordIndex) & bitMask) != 0;
}

std::size_t BitArray::size() const
{
    return bitCount_;
}

void BitArray::clear()
{
    std::fill(words_.begin(), words_.end(), 0);
}
