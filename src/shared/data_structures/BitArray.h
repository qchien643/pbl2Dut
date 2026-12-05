#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

class BitArray {
public:
    explicit BitArray(std::size_t bitCount);

    void set(std::size_t index);
    bool get(std::size_t index) const;
    std::size_t size() const;
    void clear();

private:
    std::size_t bitCount_;
    std::vector<std::uint64_t> words_;
};
