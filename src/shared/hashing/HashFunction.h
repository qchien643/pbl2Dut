#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <type_traits>

class HashFunction {
public:
    struct Result {
        std::uint64_t h1;
        std::uint64_t h2;
    };

    static Result hash(std::string_view key, std::uint32_t seed = 0);
};

template <typename Key>
struct DefaultHash {
    std::size_t operator()(const Key& key) const {
        static_assert(std::is_integral_v<Key>, "Provide a hasher for non-integral keys");
        return static_cast<std::size_t>(key);
    }
};

template <>
struct DefaultHash<std::string> {
    std::size_t operator()(const std::string& key) const {
        return static_cast<std::size_t>(HashFunction::hash(key).h1);
    }
};
