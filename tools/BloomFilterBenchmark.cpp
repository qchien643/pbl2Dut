#include "persistence/EntityFile.h"
#include "repositories/Repository.h"
#include "repositories/FilmRepository.h"
#include "shared/data_structures/BloomFilter.h"
#include "shared/hashing/DoubleHashing.h"
#include "MurmurBenchmarkHash.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <functional>
#include <iomanip>
#include <iostream>
#include <map>
#include <limits>
#include <random>
#include <stdexcept>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace {
using Clock = std::chrono::steady_clock;
volatile std::size_t consumed = 0;
const char* algorithm = "std_hash_split";
std::size_t objectBytes = 0;

void require(bool valid, const char* message)
{
    if (!valid) throw std::runtime_error(message);
}

// Experiment only: exactly the 64-bit std::hash split proposed in the discussion.
// ponytail: rebuild per process; do not persist hashes or use this split on 32-bit.
class LegacyBloomFilter
{
public:
    LegacyBloomFilter(std::size_t bits, unsigned hashes)
        : bits_(bits), hashes_(hashes), words_((bits + 63) / 64, 0)
    {
        static_assert(sizeof(std::size_t) == 8, "Experiment requires a 64-bit build");
        require(bits > 0 && hashes > 0, "Invalid Bloom parameters");
    }

    void add(std::string_view name)
    {
        visit(name, [&](std::size_t position) {
            words_[position / 64] |= std::uint64_t{1} << (position % 64);
            return true;
        });
    }

    bool mightContain(std::string_view name) const
    {
        return visit(name, [&](std::size_t position) {
            return (words_[position / 64] & (std::uint64_t{1} << (position % 64))) != 0;
        });
    }

private:
    template <typename Function>
    bool visit(std::string_view name, Function function) const
    {
        const std::uint64_t hash = std::hash<std::string_view>{}(name);
        const std::uint64_t first = static_cast<std::uint32_t>(hash);
        const std::uint64_t step = (hash >> 32) | 1ULL;
        for (unsigned i = 0; i < hashes_; ++i)
            if (!function((first + i * step) % bits_)) return false;
        return true;
    }

    std::size_t bits_;
    unsigned hashes_;
    std::vector<std::uint64_t> words_;
};

HashFunction::Result polynomialWrapHash(std::string_view key, std::uint32_t seed)
{
    std::uint64_t first = seed, second = seed;
    for (unsigned char byte : key) {
        first = first * 31 + byte + 1;
        second = second * 131 + byte + 1;
    }
    return {first, second};
}

HashFunction::Result polynomialHash(std::string_view key, std::uint32_t seed)
{
    std::uint64_t first = seed, second = seed;
    for (unsigned char byte : key) {
        first = (first * 31 + byte + 1) % 1000000007ULL;
        second = (second * 131 + byte + 1) % 1000000009ULL;
    }
    return {first, second};
}

// ponytail: benchmark-only hash injection; keep the production Bloom API unchanged.
class ComparisonBloom
{
public:
    using Hasher = HashFunction::Result (*)(std::string_view, std::uint32_t);
    ComparisonBloom(std::size_t bits, std::size_t hashes, Hasher hash)
        : bits_(bits), hashes_(hashes), hash_(hash) {}

    void add(std::string_view key)
    {
        const auto hash = hash_(key, 0);
        DoubleHashing positions(hash.h1, hash.h2, bits_.size());
        for (std::size_t i = 0; i < hashes_; ++i) bits_.set(positions.next());
    }

    bool mightContain(std::string_view key) const
    {
        const auto hash = hash_(key, 0);
        DoubleHashing positions(hash.h1, hash.h2, bits_.size());
        for (std::size_t i = 0; i < hashes_; ++i)
            if (!bits_.get(positions.next())) return false;
        return true;
    }

    void clear() { bits_.clear(); }

private:
    BitArray bits_;
    std::size_t hashes_;
    Hasher hash_;
};

struct Query { std::string split, group, title; };
struct Counts { std::size_t tp = 0, fn = 0, fp = 0, tn = 0; };

// Same snapshot allocation and exact title comparison as requireUniqueFilmTitle().
bool scan(const Repository<Film>& films, const std::string& title)
{
    LinkedList<const Film*> records;
    films.list(records);
    for (const Film* film : records)
        if (film->title() == title) return true;
    return false;
}

template <typename Function>
double measure(const std::vector<std::string>& queries, Function function)
{
    for (const auto& title : queries) consumed += function(title);
    std::vector<double> times;
    for (unsigned repetition = 0; repetition < 3; ++repetition)
    {
        std::size_t found = 0;
        const auto start = Clock::now();
        for (const auto& title : queries) found += function(title);
        times.push_back(std::chrono::duration<double, std::nano>(Clock::now() - start).count()
                        / queries.size());
        consumed += found;
    }
    std::sort(times.begin(), times.end());
    return times[1];
}

std::vector<std::string> workload(const std::vector<std::string>& positives,
                                 const std::vector<std::string>& negatives,
                                 unsigned duplicatePercent)
{
    auto present = positives;
    auto absent = negatives;
    std::mt19937 random(20261130);
    std::shuffle(present.begin(), present.end(), random);
    std::shuffle(absent.begin(), absent.end(), random);
    std::vector<std::string> result;
    for (unsigned i = 0; i < 1000; ++i)
        result.push_back(i < duplicatePercent * 10 ? present[i % present.size()]
                                                   : absent[i % absent.size()]);
    std::shuffle(result.begin(), result.end(), random);
    return result;
}

void row(const char* type, std::size_t bits, unsigned hashes, const std::string& split,
         const std::string& group, const Counts& count = {}, double ns = 0)
{
    std::cout << type << ',' << bits << ',' << hashes << ',' << split << ',' << group << ','
              << count.tp << ',' << count.fn << ',' << count.fp << ',' << count.tn << ','
              << ns << ',' << algorithm << ',' << (bits == 0 ? 0 : (bits - 1) / 64 * 8 + 8)
              << ',' << objectBytes << '\n';
}

double median(std::vector<double> values)
{
    std::sort(values.begin(), values.end());
    const auto middle = values.size() / 2;
    return values.size() % 2 ? values[middle] : (values[middle - 1] + values[middle]) / 2;
}

double lookupTime(const ComparisonBloom& filter, const std::vector<std::string>& keys)
{
    const std::size_t rounds = (100000 + keys.size() - 1) / keys.size();
    volatile std::size_t found = 0;
    const auto start = Clock::now();
    for (std::size_t round = 0; round < rounds; ++round)
        for (const auto& key : keys) found += filter.mightContain(key);
    const auto elapsed = Clock::now() - start;
    consumed += found;
    return std::chrono::duration<double, std::nano>(elapsed).count() / (rounds * keys.size());
}

void compareHashes(std::size_t n, double p, int batches, const std::vector<std::string>& positives,
                   const std::vector<Query>& queries, const std::vector<std::string>& absent)
{
    BloomFilter reference(n, p);
    const auto bits = reference.bitCount();
    const auto hashes = static_cast<unsigned>(reference.hashCount());
    ComparisonBloom filters[] = {{bits, hashes, polynomialWrapHash},
                                {bits, hashes, polynomialHash}, {bits, hashes, murmurHash}};
    std::array<std::vector<double>, 3> times[3];
    for (auto& filter : filters) {
        require(!filter.mightContain("Avatar"), "Empty filter reported presence");
        filter.add("Avatar");
        filter.add("Avatar");
        require(filter.mightContain("Avatar"), "Repeated add lost membership");
        filter.clear();
        require(!filter.mightContain("Avatar"), "Clear retained membership");
    }
    for (int batch = 0; batch <= batches; ++batch)
        for (int slot = 0; slot < 3; ++slot) {
            const int method = (batch + slot) % 3;
            auto& filter = filters[method];
            filter.clear();
            const auto start = Clock::now();
            for (const auto& title : positives) filter.add(title);
            const double insert = std::chrono::duration<double, std::nano>(Clock::now() - start).count()
                                  / positives.size();
            double present, missing;
            if (batch % 2) {
                missing = lookupTime(filter, absent);
                present = lookupTime(filter, positives);
            } else {
                present = lookupTime(filter, positives);
                missing = lookupTime(filter, absent);
            }
            if (batch) {
                times[method][0].push_back(insert);
                times[method][1].push_back(present);
                times[method][2].push_back(missing);
            }
        }
    for (const auto& title : positives) reference.add(title);
    const auto hash = polynomialHash("abc", 0);
    require(hash.h1 == 97347 && hash.h2 == 1694847, "Polynomial reference mismatch");
    const auto wrap = polynomialWrapHash("abc", 0);
    require(wrap.h1 == hash.h1 && wrap.h2 == hash.h2, "Polynomial wrap reference mismatch");
    const auto murmur = murmurHash("hello");
    require(murmur.h1 == 0xcbd8a7b341bd9b02ULL && murmur.h2 == 0x5b1e906a48ae1d19ULL,
            "Murmur reference mismatch");
    const char* names[] = {"polynomial31_131_wrap64", "polynomial31_131_modprimes", "murmur3_x64_128"};
    objectBytes = sizeof(ComparisonBloom);
    std::cout << "type,m_bits,k,split,group,tp,fn,fp,tn,median_ns,algorithm,bit_array_bytes,object_bytes\n"
              << std::fixed << std::setprecision(3);
    for (int method = 0; method < 3; ++method) {
        algorithm = names[method];
        auto& filter = filters[method];
        row("insert", bits, hashes, "dataset", "all", {}, median(times[method][0]));
        row("lookup_present", bits, hashes, "dataset", "all", {}, median(times[method][1]));
        row("lookup_absent", bits, hashes, "holdout", "all", {}, median(times[method][2]));
        Counts positive;
        for (const auto& title : positives) {
            if (filter.mightContain(title)) ++positive.tp;
            else ++positive.fn;
            if (method == 1)
                require(filter.mightContain(title) == reference.mightContain(title), "Production Bloom mismatch");
        }
        require(positive.fn == 0, "Bloom filter produced a false negative");
        std::map<std::pair<std::string, std::string>, Counts> counts;
        for (const auto& split : {"calibration", "holdout"}) counts[{split, "all"}] = positive;
        std::vector<bool> before;
        for (const auto& query : queries) {
            const bool maybe = filter.mightContain(query.title);
            before.push_back(maybe);
            if (method == 1)
                require(maybe == reference.mightContain(query.title), "Production Bloom mismatch");
            for (const auto& group : {query.group, std::string("all")}) {
                auto& count = counts[{query.split, group}];
                if (maybe) ++count.fp;
                else ++count.tn;
            }
        }
        for (const auto& title : positives) filter.add(title);
        for (std::size_t i = 0; i < queries.size(); ++i)
            require(filter.mightContain(queries[i].title) == before[i], "Duplicate add changed predictions");
        for (const auto& entry : counts)
            row("confusion", bits, hashes, entry.first.first, entry.first.second, entry.second);
    }
}
}

int main(int argc, char** argv)
{
    try
    {
        const bool automatic = argc == 5 && std::string(argv[2]) == "--auto";
        const bool comparing = (argc == 5 || argc == 6) && std::string(argv[2]) == "--compare";
        require(argc == 2 || argc == 4 || automatic || comparing,
                "Usage: BloomFilterBenchmark films.txt [m_bits k | --auto n p | --compare n p [batches]] < negatives.tsv");
        Repository<Film> films;
        FilmRepository indexedFilms;
        std::vector<std::string> positives;
        std::unordered_set<std::string> truth;
        for (const auto& record : fileio::readTable(argv[1], fileio::filmHeader, fileio::legacyFilmHeader))
        {
            const Film film = fileio::readFilm(record);
            require(films.insert(film), "Duplicate film ID");
            if (automatic) require(indexedFilms.insert(film), "Duplicate indexed film ID");
            require(truth.insert(film.title()).second, "Duplicate exact film title");
            positives.push_back(film.title());
        }
        require(!positives.empty(), "No films");
        std::vector<Query> queries;
        std::map<std::string, std::vector<std::string>> negatives;
        std::unordered_set<std::string> seen;
        std::string line;
        while (std::getline(std::cin, line))
        {
            const auto first = line.find('\t');
            const auto second = line.find('\t', first == line.npos ? first : first + 1);
            require(first != line.npos && second != line.npos, "Invalid negative query row");
            Query query{line.substr(0, first), line.substr(first + 1, second - first - 1),
                        line.substr(second + 1)};
            require(query.split == "calibration" || query.split == "holdout", "Invalid split");
            require(query.group == "real_unseen" || query.group == "near_miss"
                    || query.group == "random_same_length", "Invalid negative group");
            fileio::validateUtf8(query.title);
            require(!query.title.empty() && query.title.front() != ' ' && query.title.back() != ' ',
                    "Negative titles must already be trimmed");
            require(!truth.count(query.title), "Negative query exists in the repository");
            require(seen.insert(query.title).second, "Repeated negative query across splits/groups");
            negatives[query.split].push_back(query.title);
            queries.push_back(std::move(query));
        }
        require(std::cin.eof(), "Could not read negative queries");
        require(!negatives["calibration"].empty() && !negatives["holdout"].empty(), "Missing split");

        if (comparing) {
            std::size_t n = 0, parsed = 0;
            const std::string_view text(argv[3]);
            const auto result = std::from_chars(text.data(), text.data() + text.size(), n);
            // ponytail: coursework-sized experiment; raise this cap for a separately budgeted large-data run.
            require(result.ec == std::errc{} && result.ptr == text.data() + text.size()
                    && n > 0 && n <= 100000, "Expected elements must be 1..100000");
            const auto p = std::stod(argv[4], &parsed);
            require(parsed == std::string(argv[4]).size(), "Invalid p");
            int batches = 9;
            if (argc == 6) {
                const std::string_view value(argv[5]);
                const auto batch = std::from_chars(value.data(), value.data() + value.size(), batches);
                require(batch.ec == std::errc{} && batch.ptr == value.data() + value.size()
                        && batches >= 1 && batches <= 101, "Batches must be 1..101");
            }
            compareHashes(n, p, batches, positives, queries, negatives["holdout"]);
            return 0;
        }

        LegacyBloomFilter empty(64, 3);
        require(!empty.mightContain("Avatar"), "Empty filter reported presence");
        empty.add("Avatar");
        empty.add("Avatar");
        require(empty.mightContain("Avatar"), "Repeated insertion lost membership");

        std::vector<std::pair<std::size_t, unsigned>> configurations;
        if (argc == 4)
        {
            const auto bits = std::stoull(argv[2]);
            const auto hashes = std::stoul(argv[3]);
            require(bits > 0 && bits <= 1048576 && hashes > 0 && hashes <= 32, "Parameters out of range");
            configurations.push_back({bits, static_cast<unsigned>(hashes)});
        }
        else if (!automatic)
            for (std::size_t bits : {4096, 8192, 9600, 16384, 32768})
                for (unsigned hashes = 1; hashes <= 12; ++hashes)
                    configurations.push_back({bits, hashes});

        algorithm = automatic ? "polynomial31_131_modprimes" : "std_hash_split";
        objectBytes = automatic ? sizeof(BloomFilter) : sizeof(LegacyBloomFilter);
        std::cout << "type,m_bits,k,split,group,tp,fn,fp,tn,median_ns,algorithm,bit_array_bytes,object_bytes\n"
                  << std::fixed << std::setprecision(3);
        const auto calibrationWork = workload(positives, negatives["calibration"], 10);
        row("scan", 0, 0, "calibration", "10pct_duplicates", {},
            measure(calibrationWork, [&](const auto& title) { return scan(films, title); }));
        const auto evaluate = [&](auto& filter, std::size_t bits, unsigned hashes, bool details) {
            Counts positive;
            for (const auto& title : positives)
                if (filter.mightContain(title)) ++positive.tp;
                else ++positive.fn;
            require(positive.fn == 0, "Bloom filter produced a false negative");
            std::map<std::pair<std::string, std::string>, Counts> counts;
            for (const auto& split : {"calibration", "holdout"}) counts[{split, "all"}] = positive;
            for (const Query& query : queries)
            {
                const bool maybe = filter.mightContain(query.title);
                for (const auto& group : {query.group, std::string("all")})
                {
                    auto& count = counts[{query.split, group}];
                    if (maybe) ++count.fp;
                    else ++count.tn;
                }
            }
            for (const auto& entry : counts)
                row("confusion", bits, hashes, entry.first.first, entry.first.second, entry.second);
            // Every positive Bloom response must still be confirmed by an exact lookup.
            for (const Query& query : queries)
                if (filter.mightContain(query.title))
                    require(!scan(films, query.title), "Exact fallback rejected a genuinely new title");
            const auto gated = [&](const auto& title) {
                return filter.mightContain(title) && scan(films, title);
            };
            row("bloom", bits, hashes, "calibration", "10pct_duplicates", {},
                measure(calibrationWork, [&](const auto& title) { return filter.mightContain(title); }));
            row("gated", bits, hashes, "calibration", "10pct_duplicates", {}, measure(calibrationWork, gated));
            if (details)
                for (unsigned duplicatePercent : {0, 10, 50, 100})
                {
                    const auto work = workload(positives, negatives["holdout"], duplicatePercent);
                    for (const auto& title : work)
                        require(gated(title) == (truth.count(title) != 0), "Gated result differs from truth");
                    const auto group = std::to_string(duplicatePercent) + "pct_duplicates";
                    row("scan", bits, hashes, "holdout", group, {},
                        measure(work, [&](const auto& title) { return scan(films, title); }));
                    row("gated", bits, hashes, "holdout", group, {}, measure(work, gated));
                }
        };
        if (automatic)
        {
            std::size_t parsed = 0;
            const std::string nText = argv[3];
            require(!nText.empty() && nText.find_first_not_of("0123456789") == nText.npos, "Invalid n");
            const auto n = std::stoull(nText, &parsed);
            require(parsed == nText.size() && n <= std::numeric_limits<std::size_t>::max(), "Invalid n");
            const auto p = std::stod(argv[4], &parsed);
            require(parsed == std::string(argv[4]).size(), "Invalid p");
            BloomFilter filter(static_cast<std::size_t>(n), p);
            std::vector<double> insertTimes;
            for (unsigned repetition = 0; repetition < 4; ++repetition)
            {
                filter.clear();
                const auto start = Clock::now();
                for (const auto& title : positives) filter.add(title);
                const double ns = std::chrono::duration<double, std::nano>(Clock::now() - start).count()
                                  / positives.size();
                consumed += filter.mightContain(positives.front());
                if (repetition != 0) insertTimes.push_back(ns);
            }
            std::sort(insertTimes.begin(), insertTimes.end());
            row("insert", filter.bitCount(), filter.hashCount(), "dataset", "all", {}, insertTimes[1]);
            evaluate(filter, filter.bitCount(), static_cast<unsigned>(filter.hashCount()), true);
            for (const auto& title : positives)
                require(indexedFilms.titleExistsExact(title), "Repository missed an existing title");
            for (const auto& query : queries)
                require(!indexedFilms.titleExistsExact(query.title), "Repository rejected a new title");
            objectBytes = 0; // Repository storage is not instrumented by these timing rows.
            for (unsigned percent : {0, 10, 50, 100})
            {
                const auto work = workload(positives, negatives["holdout"], percent);
                const auto group = std::to_string(percent) + "pct_duplicates";
                // Repository owns fixed n/p; zero m/k denotes no storage instrumentation here.
                row("repository", 0, 0, "holdout", group, {}, measure(work, [&](const auto& title) {
                    return indexedFilms.titleExistsExact(title);
                }));
                row("direct_scan", 0, 0, "holdout", group, {}, measure(work, [&](const auto& title) {
                    for (const Film& film : films) if (film.title() == title) return true;
                    return false;
                }));
            }
        }
        else for (const auto& configuration : configurations)
        {
            LegacyBloomFilter filter(configuration.first, configuration.second);
            for (const auto& title : positives) filter.add(title);
            evaluate(filter, configuration.first, configuration.second, argc == 4);
        }
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
