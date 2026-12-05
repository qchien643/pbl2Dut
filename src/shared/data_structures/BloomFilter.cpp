#include "shared/data_structures/BloomFilter.h"
#include "shared/hashing/DoubleHashing.h"
#include "shared/hashing/HashFunction.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace {
std::size_t calculateBitCount(std::size_t expectedElements, double falsePositiveRate)
{
    if (expectedElements == 0 || !std::isfinite(falsePositiveRate)
        || falsePositiveRate <= 0 || falsePositiveRate >= 1) {
        throw std::invalid_argument("Bloom filter requires n > 0 and finite 0 < p < 1");
    }
    const long double ln2 = std::log(2.0L);
    const long double requiredBits = std::ceil(-static_cast<long double>(expectedElements)
        * std::log(static_cast<long double>(falsePositiveRate)) / (ln2 * ln2));
    // Round m up to a power of two so DoubleHashing can use a mask.
    std::size_t roundedBits = 1;
    while (static_cast<long double>(roundedBits) < requiredBits) {
        if (roundedBits > std::numeric_limits<std::size_t>::max() / 2) {
            throw std::length_error("Bloom filter bit count overflow");
        }
        roundedBits *= 2;
    }
    return roundedBits;
}
}

BloomFilter::BloomFilter(std::size_t expectedElements, double falsePositiveRate, std::uint32_t seed)
    : bits_(calculateBitCount(expectedElements, falsePositiveRate)), seed_(seed)
{
    const long double optimal = std::round(static_cast<long double>(bits_.size())
        / expectedElements * std::log(2.0L));
    hashCount_ = static_cast<std::size_t>(std::max(1.0L, optimal));
}

void BloomFilter::add(std::string_view key)
{
    const HashFunction::Result hash = HashFunction::hash(key, seed_);
    DoubleHashing positions(hash.h1, hash.h2, bits_.size());
    for (std::size_t i = 0; i < hashCount_; ++i) {
        bits_.set(positions.next());
    }
}

bool BloomFilter::mightContain(std::string_view key) const
{
    const HashFunction::Result hash = HashFunction::hash(key, seed_);
    DoubleHashing positions(hash.h1, hash.h2, bits_.size());
    for (std::size_t i = 0; i < hashCount_; ++i) {
        if (!bits_.get(positions.next())) {
            return false;
        }
    }
    return true;
}

void BloomFilter::clear()
{
    bits_.clear();
}

std::size_t BloomFilter::bitCount() const
{
    return bits_.size();
}

std::size_t BloomFilter::hashCount() const
{
    return hashCount_;
}
