#ifdef NDEBUG
#undef NDEBUG
#endif

#include "shared/data_structures/BitArray.h"
#include "shared/data_structures/BloomFilter.h"
#include "shared/hashing/DoubleHashing.h"
#include "shared/hashing/HashFunction.h"

#include <array>
#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
template <typename Exception, typename Function>
void expectThrow(Function function)
{
    bool caught = false;
    try {
        function();
    } catch (const Exception&) {
        caught = true;
    }
    assert(caught);
}

void testBits()
{
    BitArray bits(130);
    assert(bits.size() == 130);
    for (std::size_t i = 0; i < bits.size(); ++i) assert(!bits.get(i));
    for (std::size_t i : {0, 63, 64, 127, 128, 129}) {
        bits.set(i);
        bits.set(i);
    }
    for (std::size_t i = 0; i < bits.size(); ++i) {
        assert(bits.get(i) == (i == 0 || i == 63 || i == 64 || i >= 127));
    }
    expectThrow<std::out_of_range>([&] { bits.set(130); });
    expectThrow<std::out_of_range>([&] { bits.get(std::numeric_limits<std::size_t>::max()); });
    expectThrow<std::invalid_argument>([] { BitArray invalid(0); });
    bits.clear();
    bits.clear();
    for (std::size_t i = 0; i < bits.size(); ++i) assert(!bits.get(i));
}

void testHashReference()
{
    const auto abc = HashFunction::hash("abc");
    assert(abc.h1 == 97347 && abc.h2 == 1694847);
    // Evaluated independently as a sum of powers modulo each prime.
    const auto alphabet = HashFunction::hash("abcdefghijklmnopqrstuvwxyz");
    assert(alphabet.h1 == 273520194 && alphabet.h2 == 90883567);
    const auto utf8 = HashFunction::hash("Đà Nẵng");
    assert(utf8.h1 == 528209903 && utf8.h2 == 740297175);
    const auto empty = HashFunction::hash({});
    assert(empty.h1 == 0 && empty.h2 == 0);
    const auto seededEmpty = HashFunction::hash({}, 0xffffffffU);
    assert(seededEmpty.h1 == 294967267 && seededEmpty.h2 == 294967259);
    const std::string bytes("A\0B\xff", 4);
    const auto first = HashFunction::hash(bytes, 42);
    assert(first.h1 == 40757382 && first.h2 == 517396774);
    const auto repeat = HashFunction::hash(bytes, 42);
    const auto other = HashFunction::hash(bytes, 43);
    assert(first.h1 == repeat.h1 && first.h2 == repeat.h2);
    assert(first.h1 != other.h1 || first.h2 != other.h2);
}

void testHashByteViews()
{
    const auto hello = HashFunction::hash("hello");
    assert(hello.h1 == 100116627 && hello.h2 == 153681648);
    for (std::size_t length = 0; length <= 80; ++length) {
        std::string key(length, '\0');
        for (std::size_t i = 0; i < length; ++i) key[i] = static_cast<char>(i * 37);
        for (std::uint32_t seed : {0U, 42U, 0xffffffffU}) {
            const auto expected = HashFunction::hash(key, seed);
            for (std::size_t offset = 1; offset <= 7; ++offset) {
                const std::string storage = std::string(offset, 'x') + key;
                const auto actual = HashFunction::hash(
                    std::string_view(storage.data() + offset, length), seed);
                assert(actual.h1 == expected.h1 && actual.h2 == expected.h2);
            }
        }
    }
}

void testHashDistribution()
{
    std::array<unsigned, 256> first{}, second{};
    unsigned equalBuckets = 0;
    for (unsigned i = 0; i < 65536; ++i) {
        const auto hash = HashFunction::hash("distribution/" + std::to_string(i));
        ++first[hash.h1 & 255];
        ++second[hash.h2 & 255];
        equalBuckets += ((hash.h1 & 255) == (hash.h2 & 255));
    }
    double chi1 = 0;
    double chi2 = 0;
    for (unsigned i = 0; i < 256; ++i) {
        chi1 += std::pow(static_cast<double>(first[i]) - 256, 2) / 256;
        chi2 += std::pow(static_cast<double>(second[i]) - 256, 2) / 256;
    }
    // Polynomial has biased low bits on this patterned corpus; record, do not claim uniformity.
    assert(chi1 == 16758.5703125 && chi2 == 44.9921875 && equalBuckets == 0);
    std::cout << "Hash distribution: chi-square=" << chi1 << ',' << chi2
              << ", equal low-byte buckets=" << equalBuckets << "/65536\n";
}

void testCycles()
{
    for (std::size_t bits : {1, 2, 64, 1024}) {
        for (std::uint64_t step : {0ULL, 1ULL, 2ULL, 64ULL, 0xffffffffffffffffULL}) {
            DoubleHashing positions(0xfffffffffffffffdULL, step, bits);
            const std::size_t start = static_cast<std::size_t>(0xfffffffffffffffdULL & (bits - 1));
            BitArray seen(bits);
            for (std::size_t i = 0; i < bits; ++i) {
                const auto position = positions.next();
                assert(position < bits && !seen.get(position));
                seen.set(position);
            }
            assert(positions.next() == start);
        }
    }
    expectThrow<std::invalid_argument>([] { DoubleHashing invalid(1, 2, 0); });
    expectThrow<std::invalid_argument>([] { DoubleHashing invalid(1, 2, 96); });
}

void testFilter()
{
    BloomFilter filter(1000, .01);
    assert(filter.bitCount() == 16384 && filter.hashCount() == 11);
    assert(!filter.mightContain("Avatar") && !filter.mightContain({}));
    std::vector<std::string> keys{"", "Đà Nẵng", std::string("A\0B", 3), std::string(4096, 'x')};
    for (unsigned i = 0; i < 996; ++i) keys.push_back("present/" + std::to_string(i));
    for (const auto& key : keys) filter.add(key);
    for (const auto& key : keys) assert(filter.mightContain(key));
    std::vector<bool> before;
    for (unsigned i = 0; i < 10000; ++i) before.push_back(filter.mightContain("absent/" + std::to_string(i)));
    for (const auto& key : keys) filter.add(key);
    unsigned falsePositives = 0;
    for (unsigned i = 0; i < 10000; ++i) {
        const bool result = filter.mightContain("absent/" + std::to_string(i));
        assert(result == before[i]);
        falsePositives += result;
    }
    assert(falsePositives < 100); // Broad regression ceiling, not a universal FPR guarantee.
    std::cout << "Bloom synthetic FPR: " << falsePositives << "/10000\n";
    filter.clear();
    for (const auto& key : keys) assert(!filter.mightContain(key));
    assert(filter.bitCount() == 16384 && filter.hashCount() == 11);
    filter.add("after clear");
    assert(filter.mightContain("after clear"));
    BloomFilter tiny(1, .9);
    assert(tiny.bitCount() == 1 && tiny.hashCount() == 1);
    tiny.add("x");
    assert(tiny.mightContain("x"));
    BloomFilter seeded(1000, .01, 42);
    for (const auto& key : keys) seeded.add(key);
    for (const auto& key : keys) assert(seeded.mightContain(key));
    BloomFilter verySmallP(1, std::numeric_limits<double>::denorm_min());
    verySmallP.add("small p");
    assert(verySmallP.mightContain("small p"));
    BloomFilter nearOne(1000, std::nextafter(1., 0.));
    assert(nearOne.hashCount() >= 1);
    BloomFilter overCapacity(2, .01);
    const auto originalSize = overCapacity.bitCount();
    for (const auto& key : keys) overCapacity.add(key);
    assert(overCapacity.bitCount() == originalSize);
    for (const auto& key : keys) assert(overCapacity.mightContain(key));
    expectThrow<std::invalid_argument>([] { BloomFilter invalid(0, .01); });
    for (double p : {0., 1., -.1, 1.1, std::numeric_limits<double>::infinity(),
                     std::numeric_limits<double>::quiet_NaN()}) {
        expectThrow<std::invalid_argument>([&] { BloomFilter invalid(1000, p); });
    }
    expectThrow<std::length_error>([] {
        BloomFilter invalid(std::numeric_limits<std::size_t>::max(), .01);
    });
    expectThrow<std::length_error>([] {
        BloomFilter invalid(std::numeric_limits<std::size_t>::max(),
                            std::numeric_limits<double>::denorm_min());
    });
}
}

int main()
{
    testBits();
    testHashReference();
    testHashByteViews();
    testHashDistribution();
    testCycles();
    testFilter();
    std::cout << "BloomFilter tests passed\n";
}
