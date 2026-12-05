#include "shared/hashing/DoubleHashing.h"

#include <stdexcept>

DoubleHashing::DoubleHashing(std::uint64_t h1, std::uint64_t h2, std::size_t bitCount)
{
    if (bitCount == 0 || (bitCount & (bitCount - 1)) != 0) {
        throw std::invalid_argument("Double hashing requires a power-of-two bit count");
    }
    mask_ = bitCount - 1;
    position_ = h1 & mask_;
    step_ = h2 | 1ULL;
}

std::size_t DoubleHashing::next()
{
    const std::size_t result = static_cast<std::size_t>(position_);
    // Odd step has a full cycle modulo a power of two. Unsigned overflow is defined.
    position_ = (position_ + step_) & mask_;
    return result;
}
