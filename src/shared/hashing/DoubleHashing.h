#pragma once

#include <cstddef>
#include <cstdint>

class DoubleHashing {
public:
    DoubleHashing(std::uint64_t h1, std::uint64_t h2, std::size_t bitCount);
    std::size_t next();

private:
    std::uint64_t position_;
    std::uint64_t step_;
    std::uint64_t mask_;
};
