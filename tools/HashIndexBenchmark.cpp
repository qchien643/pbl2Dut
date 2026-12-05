#include "shared/data_structures/HashTable.h"
#include "persistence/CinemaDatabase.h"
#include "shared/helpers/DateTimeHelper.h"
#include "shared/helpers/TextNormalization.h"
#include "shared/helpers/TextSearch.h"
#include "repositories/TrigramIndex.h"
#include "MurmurBenchmarkHash.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <limits>
#include <map>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace {
using Clock = std::chrono::steady_clock;
volatile std::size_t consumed = 0;
const unsigned seed = 20261201;

void require(bool valid, const char* message)
{
    if (!valid) throw std::runtime_error(message);
}

std::array<char, 8> integerBytes(EntityId key)
{
    std::array<char, 8> bytes{};
    const auto value = static_cast<std::uint64_t>(key);
    for (unsigned i = 0; i < bytes.size(); ++i)
        bytes[i] = static_cast<char>((value >> (8 * i)) & 255);
    return bytes;
}

struct PolynomialHash {
    std::size_t operator()(std::string_view key) const
    {
        return static_cast<std::size_t>(HashFunction::hash(key).h1);
    }

    std::size_t operator()(EntityId key) const
    {
        const auto bytes = integerBytes(key);
        return (*this)(std::string_view(bytes.data(), bytes.size()));
    }
};

struct MurmurHash {
    std::size_t operator()(std::string_view key) const
    {
        return static_cast<std::size_t>(murmurHash(key).h1);
    }

    std::size_t operator()(EntityId key) const
    {
        const auto bytes = integerBytes(key);
        return (*this)(std::string_view(bytes.data(), bytes.size()));
    }
};

struct BucketStats {
    std::size_t longest = 0;
    std::size_t collisions = 0;
    double hitComparisons = 0;
    double missComparisons = 0;
};

template <typename Key, typename Hasher>
BucketStats bucketStats(const std::vector<Key>& hits, const std::vector<Key>& misses,
                        std::size_t buckets, Hasher hash)
{
    std::vector<std::size_t> lengths(buckets);
    for (const auto& key : hits) ++lengths[hash(key) % buckets];
    BucketStats stats;
    for (const auto length : lengths) {
        stats.longest = std::max(stats.longest, length);
        if (length) stats.collisions += length - 1;
        stats.hitComparisons += static_cast<double>(length) * (length + 1) / 2;
    }
    for (const auto& key : misses) stats.missComparisons += lengths[hash(key) % buckets];
    stats.hitComparisons /= hits.size();
    stats.missComparisons /= misses.size();
    return stats;
}

template <typename Table, typename Key>
double lookupTime(const Table& table, const std::vector<Key>& keys)
{
    const std::size_t rounds = (100000 + keys.size() - 1) / keys.size();
    volatile std::size_t checksum = 0;
    const auto start = Clock::now();
    for (std::size_t round = 0; round < rounds; ++round)
        for (const auto& key : keys) {
            const auto* value = table.find(key);
            checksum += value ? *value : 1;
        }
    const auto elapsed = Clock::now() - start;
    consumed += checksum;
    return std::chrono::duration<double, std::nano>(elapsed).count() / (rounds * keys.size());
}

struct Result {
    std::vector<double> build, hit, miss;
    std::size_t buckets = 0;
    BucketStats stats;
};

// ponytail: HashTable with posting counts only; use repository benchmarks for full query/CRUD cost.
template <typename Key, typename Hasher>
void measure(const std::vector<Key>& input, const std::vector<Key>& hits,
             const std::vector<Key>& misses, const std::map<Key, std::size_t>& expected,
             bool recording, Result& result, Hasher hash)
{
    const auto start = Clock::now();
    HashTable<Key, std::size_t, Hasher> table(8, hash);
    for (const auto& key : input) {
        auto* count = table.find(key);
        if (count) ++*count;
        else require(table.insert(key, 1), "Insert failed");
    }
    const double build = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    require(table.size() == expected.size(), "Wrong index size");
    for (const auto& item : expected) {
        const auto* count = table.find(item.first);
        require(count && *count == item.second, "Wrong posting count");
    }
    for (const auto& key : misses) require(table.find(key) == nullptr, "False lookup result");
    double hit, miss;
    if (result.hit.size() % 2 == 0) {
        hit = lookupTime(table, hits);
        miss = lookupTime(table, misses);
    } else {
        miss = lookupTime(table, misses);
        hit = lookupTime(table, hits);
    }
    if (recording) {
        result.build.push_back(build);
        result.hit.push_back(hit);
        result.miss.push_back(miss);
    }
    if (!result.buckets) {
        result.buckets = table.bucketCount();
        result.stats = bucketStats(hits, misses, result.buckets, hash);
    }
}

double median(std::vector<double> values)
{
    std::sort(values.begin(), values.end());
    const auto middle = values.size() / 2;
    return values.size() % 2 ? values[middle] : (values[middle - 1] + values[middle]) / 2;
}

template <typename Hasher>
double rebuild(TrigramIndex<Film, Hasher>& index, const FilmRepository& films)
{
    LinkedList<const Film*> records;
    films.list(records);
    const auto start = Clock::now();
    TrigramIndex<Film, Hasher> fresh;
    for (const Film* film : records)
        fresh.write(*film, film->normalizedTitle(), [film] { return film; });
    const double ms = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    index.swap(fresh);
    return ms;
}

template <typename Hasher>
void search(const TrigramIndex<Film, Hasher>& index, const std::string& query,
            LinkedList<const Film*>& result)
{
    const auto words = text_search::queryWords(text_normalization::normalize(query));
    LinkedList<const Film*> matches;
    for (const Film* film : index.candidates(words))
        if (text_search::matches(film->normalizedTitle(), words)) matches.pushBack(film);
    result.swap(matches);
}

std::vector<EntityId> ids(const LinkedList<const Film*>& records)
{
    std::vector<EntityId> result;
    for (const Film* film : records) result.push_back(film->id());
    std::sort(result.begin(), result.end());
    return result;
}

template <typename Hasher>
double searchTime(const TrigramIndex<Film, Hasher>& index, const std::string& query)
{
    const auto start = Clock::now();
    for (int i = 0; i < 1000; ++i) {
        LinkedList<const Film*> result;
        search(index, query, result);
        for (const Film* film : result) consumed += static_cast<std::size_t>(film->id());
        consumed += result.size();
    }
    return std::chrono::duration<double, std::micro>(Clock::now() - start).count() / 1000;
}

void compareSearch(const FilmRepository& films, int batches)
{
    require(!films.empty(), "No films to search");
    // ponytail: representative nonempty queries, not UI traffic; add recorded queries for real-world profiling.
    const std::vector<std::string> queries{"nguyen trai", "trai nguyen", "nguy", "guy", "nguyn trai",
        "mat biec", u8"Chuyến Tàu Hoàng Hôn", "chuong", "ngu", "000777", "000777 nguyen", "zzzzzz", "the"};
    TrigramIndex<Film, PolynomialHash> polynomial;
    TrigramIndex<Film, MurmurHash> murmur;
    std::array<std::vector<double>, 2> builds;
    std::vector<std::array<std::vector<double>, 2>> times(queries.size());
    std::vector<std::vector<EntityId>> expected;
    for (const auto& query : queries) {
        LinkedList<const Film*> scanned, production;
        films.searchTitleSequential(query, scanned);
        films.searchTitle(query, production);
        expected.push_back(ids(scanned));
        require(ids(production) == expected.back(), "Production and scan disagree");
    }
    for (int batch = 0; batch <= batches; ++batch) {
        double build[2];
        if (batch % 2 == 0) {
            build[0] = rebuild(polynomial, films);
            build[1] = rebuild(murmur, films);
        } else {
            build[1] = rebuild(murmur, films);
            build[0] = rebuild(polynomial, films);
        }
        if (batch) {
            builds[0].push_back(build[0]);
            builds[1].push_back(build[1]);
        }
        for (std::size_t q = 0; q < queries.size(); ++q) {
            LinkedList<const Film*> first, second;
            search(polynomial, queries[q], first);
            search(murmur, queries[q], second);
            require(ids(first) == expected[q] && ids(second) == expected[q], "Hasher search and scan disagree");
            double elapsed[2];
            if ((batch + q) % 2 == 0) {
                elapsed[0] = searchTime(polynomial, queries[q]);
                elapsed[1] = searchTime(murmur, queries[q]);
            } else {
                elapsed[1] = searchTime(murmur, queries[q]);
                elapsed[0] = searchTime(polynomial, queries[q]);
            }
            if (batch) {
                times[q][0].push_back(elapsed[0]);
                times[q][1].push_back(elapsed[1]);
            }
        }
    }
    std::cout << std::fixed << std::setprecision(4)
              << "# mode=search,films=" << films.size() << ",batches=" << batches
              << ",repetitions_per_query=1000,query_count=" << queries.size()
              << ",warmup_batches=1,murmur_seed=0,polynomial=prime31_byte_plus_one,modulus=1000000007\n"
              << "# index_build_polynomial_ms=" << median(builds[0])
              << ",index_build_murmur_ms=" << median(builds[1]) << '\n'
              << "query,matches,polynomial_us,murmur_us,murmur_over_polynomial,delta_us,polynomial_min_us,polynomial_max_us,murmur_min_us,murmur_max_us\n";
    for (std::size_t q = 0; q < queries.size(); ++q) {
        const double first = median(times[q][0]), second = median(times[q][1]);
        std::cout << queries[q] << ',' << expected[q].size() << ',' << first << ',' << second
                  << ',' << second / first << ',' << second - first;
        for (const auto& values : times[q])
            std::cout << ',' << *std::min_element(values.begin(), values.end())
                      << ',' << *std::max_element(values.begin(), values.end());
        std::cout << '\n';
    }
    std::cerr << "HashSearch checks passed: both hashers match scan and production; checksum=" << consumed << '\n';
}

template <typename Key>
void compare(const char* column, const std::vector<Key>& input, std::vector<Key> misses, int batches)
{
    require(!input.empty() && !misses.empty(), "Empty benchmark workload");
    std::map<Key, std::size_t> expected;
    for (const auto& key : input) ++expected[key];
    std::vector<Key> hits;
    for (const auto& item : expected) hits.push_back(item.first);
    std::mt19937 random(seed);
    std::shuffle(hits.begin(), hits.end(), random);
    std::shuffle(misses.begin(), misses.end(), random);
    Result results[3];
    const int methods = std::is_integral_v<Key> ? 3 : 2;
    for (int batch = 0; batch <= batches; ++batch) {
        for (int slot = 0; slot < methods; ++slot) {
            switch ((batch + slot) % methods) {
            case 0: measure(input, hits, misses, expected, batch != 0, results[0], PolynomialHash{}); break;
            case 1: measure(input, hits, misses, expected, batch != 0, results[1], MurmurHash{}); break;
            case 2:
                if constexpr (std::is_integral_v<Key>)
                    measure(input, hits, misses, expected, batch != 0, results[2], DefaultHash<Key>{});
                break;
            }
        }
    }
    const char* names[] = {"polynomial31_prime_h1", "murmur3_h1", "identity"};
    for (int i = 0; i < methods; ++i) {
        const auto& result = results[i];
        require(result.buckets == results[0].buckets, "Different bucket counts");
        std::cout << column << ',' << names[i] << ',' << input.size() << ',' << hits.size()
                  << ',' << misses.size() << ',' << result.buckets
                  << ',' << static_cast<double>(hits.size()) / result.buckets
                  << ',' << median(result.build) << ',' << median(result.hit) << ',' << median(result.miss)
                  << ',' << result.stats.longest << ',' << result.stats.collisions
                  << ',' << result.stats.hitComparisons << ',' << result.stats.missComparisons << '\n';
    }
}

std::vector<EntityId> absentIds(const std::vector<EntityId>& input)
{
    require(!input.empty(), "No numeric keys");
    const auto maximum = *std::max_element(input.begin(), input.end());
    const auto count = std::set<EntityId>(input.begin(), input.end()).size();
    require(maximum <= std::numeric_limits<EntityId>::max() - static_cast<EntityId>(count), "Miss key overflow");
    std::vector<EntityId> misses;
    for (std::size_t i = 1; i <= count; ++i) misses.push_back(maximum + static_cast<EntityId>(i));
    return misses;
}

std::vector<std::string> absentTrigrams(const std::vector<std::string>& input)
{
    const std::set<std::string> known(input.begin(), input.end());
    std::vector<std::string> misses;
    for (char a = 'a'; a <= 'z'; ++a)
        for (char b = 'a'; b <= 'z'; ++b)
            for (char c = 'a'; c <= 'z'; ++c) {
                const std::string key{a, b, c};
                if (!known.count(key)) misses.push_back(key);
            }
    std::mt19937 random(seed);
    std::shuffle(misses.begin(), misses.end(), random);
    if (misses.size() > known.size()) misses.resize(known.size());
    return misses;
}

EntityId dateKey(const std::string& date)
{
    EntityId key = 0;
    for (std::size_t i = 0; i < 10; ++i)
        if (i != 4 && i != 7) key = key * 10 + date.at(i) - '0';
    return key;
}

void selfCheck()
{
    require(PolynomialHash{}("abc") == 97347, "Polynomial reference mismatch");
    const auto bytes = integerBytes(0x0102030405060708LL);
    require(bytes.front() == 8 && bytes.back() == 1, "Integer byte order mismatch");
    require(PolynomialHash{}("abc") == DefaultHash<std::string>{}("abc"), "Polynomial adapter mismatch");
    const auto murmur = murmurHash("hello");
    require(murmur.h1 == 0xcbd8a7b341bd9b02ULL && murmur.h2 == 0x5b1e906a48ae1d19ULL,
            "Murmur reference mismatch");
    require(dateKey("2026-12-01") == 20261201, "Date key mismatch");
    const std::vector<EntityId> hits{1, 9, 17}, misses{25};
    const auto stats = bucketStats(hits, misses, 8, DefaultHash<EntityId>{});
    require(stats.longest == 3 && stats.collisions == 2
            && stats.hitComparisons == 2 && stats.missComparisons == 3, "Comparison formula mismatch");
}
}

int main(int argc, char** argv)
{
    try {
        selfCheck();
        const bool searchMode = argc > 2 && std::string_view(argv[argc - 1]) == "--search";
        const int arguments = argc - (searchMode ? 1 : 0);
        if (arguments < 2 || arguments > 3)
            throw std::invalid_argument("Usage: HashIndexBenchmark data-directory [batches=9] [--search]");
        int batches = 9;
        if (arguments == 3) {
            const std::string_view value(argv[2]);
            const auto parsed = std::from_chars(value.data(), value.data() + value.size(), batches);
            require(parsed.ec == std::errc{} && parsed.ptr == value.data() + value.size()
                    && batches >= 1 && batches <= 101, "Batches must be 1..101");
        }
        CinemaDatabase data(argv[1]);
        require(data.load() == CinemaDatabase::LoadResult::Loaded, "Cannot load dataset");
        if (searchMode) {
            compareSearch(data.films, batches);
            return 0;
        }
        std::vector<std::string> trigrams;
        LinkedList<const Film*> filmRecords;
        data.films.list(filmRecords);
        for (const Film* film : filmRecords) {
            const auto keys = text_search::makeTrigrams(film->normalizedTitle());
            trigrams.insert(trigrams.end(), keys.begin(), keys.end());
        }
        std::vector<EntityId> tickets, dates, films;
        std::string lastDate;
        for (const auto& ticket : data.tickets) tickets.push_back(ticket.id());
        LinkedList<const Screening*> screeningRecords;
        data.screenings.list(screeningRecords);
        for (const Screening* record : screeningRecords) {
            const Screening& screening = *record;
            dates.push_back(dateKey(screening.startTime()));
            films.push_back(screening.filmId());
            lastDate = std::max(lastDate, screening.startTime().substr(0, 10));
        }
        require(!lastDate.empty(), "No screenings");
        std::vector<EntityId> absentDates;
        const auto lastMinute = date_time::toMinutes(lastDate + " 00:00");
        const auto days = std::set<EntityId>(dates.begin(), dates.end()).size();
        for (std::size_t i = 1; i <= days; ++i)
            absentDates.push_back(dateKey(date_time::fromMinutes(
                date_time::addMinutes(lastMinute, static_cast<std::int64_t>(i) * 1440))));
        std::cout << "# dataset=" << argv[1] << ",batches=" << batches << ",shuffle_seed=" << seed
                  << ",murmur_seed=0,polynomial=prime31_byte_plus_one,modulus=1000000007,size_t_bits=" << sizeof(std::size_t) * 8
                  << ",integer_encoding=u64le\n"
                  << "# min_lookups_per_batch=100000,warmup_batches=1,comparison_stats=exact_uniform_mean\n"
                  << "column,hash,source_entries,distinct_keys,miss_keys,buckets,load_factor,build_ms,hit_ns,miss_ns,max_bucket,collisions,hit_comparisons,miss_comparisons\n"
                  << std::fixed << std::setprecision(4);
        compare("film_title_trigram", trigrams, absentTrigrams(trigrams), batches);
        compare("ticket_id", tickets, absentIds(tickets), batches);
        compare("screening_date", dates, absentDates, batches);
        compare("screening_film_id", films, absentIds(films), batches);
        std::cerr << "HashIndex checks passed; checksum=" << consumed << '\n';
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
