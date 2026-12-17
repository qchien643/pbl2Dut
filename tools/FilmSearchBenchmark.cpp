#include "persistence/CinemaDatabase.h"
#include "shared/helpers/DateTimeHelper.h"
#include "shared/helpers/TextSearch.h"
#include "shared/helpers/TextNormalization.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
using Clock = std::chrono::steady_clock;
using Ids = std::vector<EntityId>;
volatile std::size_t consumed = 0;

Ids indexed(const FilmRepository& films, const std::string& query)
{
    LinkedList<const Film*> matches;
    films.searchTitle(query, matches);
    Ids result;
    for (const Film* film : matches) result.push_back(film->id());
    std::sort(result.begin(), result.end());
    return result;
}

Ids scan(const FilmRepository& films, const std::string& query)
{
    LinkedList<const Film*> matches;
    films.searchTitleSequential(query, matches);
    Ids result;
    for (const Film* film : matches) result.push_back(film->id());
    std::sort(result.begin(), result.end());
    return result;
}

Ids directScan(const FilmRepository& films, const std::string& query)
{
    const auto words = text_search::queryWords(text_normalization::normalize(query));
    LinkedList<const Film*> matches;
    for (const Film& film : films)
        if (text_search::matches(film.normalizedTitle(), words)) matches.pushBack(&film);
    Ids result;
    for (const Film* film : matches) result.push_back(film->id());
    std::sort(result.begin(), result.end());
    return result;
}

double median(std::vector<double> values)
{
    std::sort(values.begin(), values.end());
    return values[values.size() / 2];
}

template <typename Store>
std::array<double, 3> writeCosts(const FilmRepository& source)
{
    Store store;
    for (const Film& film : source) store.insert(film);
    std::vector<Film> candidates, updates;
    const EntityId firstId = store.nextId();
    for (const Film& film : source)
    {
        if (candidates.size() == 100) break;
        candidates.emplace_back(firstId + candidates.size(), film.title() + " benchmark",
                                film.durationMinutes());
        const Film& candidate = candidates.back();
        updates.emplace_back(candidate.id(), candidate.title() + " updated", candidate.durationMinutes());
    }
    std::array<double, 3> elapsed;
    for (int operation = 0; operation < 3; ++operation)
    {
        const auto start = Clock::now();
        for (std::size_t i = 0; i < candidates.size(); ++i)
        {
            const Film& film = candidates[i];
            bool saved;
            if (operation == 0) saved = store.insert(film);
            else if (operation == 1) saved = store.update(film.id(), updates[i]);
            else saved = store.erase(film.id());
            if (!saved) throw std::runtime_error("Benchmark write failed");
        }
        elapsed[operation] = std::chrono::duration<double, std::micro>(Clock::now() - start).count()
            / candidates.size();
    }
    return elapsed; // Includes CRUD and index maintenance, not isolated index work.
}

template <typename Function>
double measure(Function function, int repetitions)
{
    for (int i = 0; i < 5; ++i) consumed += function().size();
    const auto start = Clock::now();
    for (int i = 0; i < repetitions; ++i) consumed += function().size();
    return std::chrono::duration<double, std::micro>(Clock::now() - start).count() / repetitions;
}

void require(bool valid, const char* message)
{
    if (!valid) throw std::runtime_error(message);
}

void validateSample(const CinemaDatabase& data)
{
    require(data.films.size() >= 1000 && !data.rooms.empty() && !data.seats.empty()
        && !data.screenings.empty() && !data.tickets.empty(), "Incomplete search dataset");
    std::vector<std::pair<EntityId, std::pair<std::int64_t, std::int64_t>>> intervals;
    LinkedList<const Screening*> records;
    data.screenings.list(records);
    for (const Screening* record : records)
    {
        const Screening& screening = *record;
        const auto start = date_time::toMinutes(screening.startTime());
        intervals.push_back({screening.auditoriumId(),
                            {start, start + screening.film().durationMinutes() + 15}});
    }
    std::sort(intervals.begin(), intervals.end());
    for (std::size_t i = 1; i < intervals.size(); ++i)
        if (intervals[i].first == intervals[i - 1].first)
            require(intervals[i - 1].second.second <= intervals[i].second.first, "Overlapping sample screenings");
    for (const auto& query : {"nguyen trai", "trai nguyen", "nguy", "guy", "nguyn trai"})
    {
        const auto ids = indexed(data.films, query);
        require(std::binary_search(ids.begin(), ids.end(), 1), "Missing required sample search result");
    }
}
}

int main(int argc, char** argv)
{
    try
    {
        if (argc < 2 || argc > 3) throw std::invalid_argument("Usage: FilmSearchBenchmark data-directory [repetitions]");
        const int repetitions = argc == 3 ? std::stoi(argv[2]) : 200;
        if (repetitions < 1 || repetitions > 100000) throw std::invalid_argument("Repetitions must be 1..100000");
        const auto start = Clock::now();
        CinemaDatabase data(argv[1]);
        require(data.load() == CinemaDatabase::LoadResult::Loaded, "Cannot load sample data");
        const double loadMs = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        data.validate();
        validateSample(data);

        LinkedList<const Film*> films;
        data.films.list(films);
        // Snapshot preparation excluded from both build timings.
        const auto indexStart = Clock::now();
        FilmRepository rebuilt;
        for (const Film* film : films) rebuilt.insert(*film);
        const double buildMs = std::chrono::duration<double, std::milli>(Clock::now() - indexStart).count();
        const auto plainStart = Clock::now();
        Repository<Film> plain;
        for (const Film* film : films) plain.insert(*film);
        const double plainMs = std::chrono::duration<double, std::milli>(Clock::now() - plainStart).count();
        std::cout << "# films=" << data.films.size() << ",rooms=" << data.rooms.size()
                  << ",seats=" << data.seats.size() << ",screenings=" << data.screenings.size()
                  << ",tickets=" << data.tickets.size() << ",repetitions=" << repetitions << '\n'
                  << "# full_load_ms=" << loadMs << ",film_load_with_title_index_ms=" << buildMs
                  << ",film_load_id_only_ms=" << plainMs << ",sizeof_film=" << sizeof(Film) << '\n';
        std::array<std::vector<double>, 3> indexedWrites, plainWrites;
        for (int batch = 0; batch < 5; ++batch)
        {
            std::array<double, 3> withIndex, idOnly;
            if (batch % 2 == 0) {
                withIndex = writeCosts<FilmRepository>(data.films);
                idOnly = writeCosts<Repository<Film>>(data.films);
            } else {
                idOnly = writeCosts<Repository<Film>>(data.films);
                withIndex = writeCosts<FilmRepository>(data.films);
            }
            for (int operation = 0; operation < 3; ++operation) {
                indexedWrites[operation].push_back(withIndex[operation]);
                plainWrites[operation].push_back(idOnly[operation]);
            }
        }
        const char* operations[] = {"insert", "update", "erase"};
        for (int operation = 0; operation < 3; ++operation)
            std::cout << "# " << operations[operation] << "_with_index_us=" << median(indexedWrites[operation])
                      << ",id_only_us=" << median(plainWrites[operation]) << '\n';
        std::cout << "query,matches,index_us,snapshot_scan_us,direct_scan_us,direct_speedup\n";
        std::cout << std::fixed << std::setprecision(3);
        for (const std::string query : {"nguyen trai", "trai nguyen", "nguy", "guy", "nguyn trai",
                                        "mat biec", u8"Chuyến Tàu Hoàng Hôn", "chuong", "ngu",
                                        "000777", "000777 nguyen", "zzzzzz"})
        {
            const Ids found = indexed(data.films, query);
            require(found == scan(data.films, query), "Index and same-rules scan disagree");
            require(found == directScan(data.films, query), "Index and direct scan disagree");
            std::vector<double> indexTimes, scanTimes, directTimes;
            for (int batch = 0; batch < 5; ++batch) {
                if (batch % 2 == 0) {
                    indexTimes.push_back(measure([&] { return indexed(data.films, query); }, repetitions));
                    directTimes.push_back(measure([&] { return directScan(data.films, query); }, repetitions));
                } else {
                    directTimes.push_back(measure([&] { return directScan(data.films, query); }, repetitions));
                    indexTimes.push_back(measure([&] { return indexed(data.films, query); }, repetitions));
                }
                scanTimes.push_back(measure([&] { return scan(data.films, query); }, repetitions));
            }
            const double indexUs = median(indexTimes), scanUs = median(scanTimes);
            const double directUs = median(directTimes);
            std::cout << query << ',' << found.size() << ',' << indexUs << ',' << scanUs << ','
                      << directUs << ',' << directUs / indexUs << '\n';
        }
        std::cerr << "Validated dataset, required examples and index/scan equality; checksum=" << consumed << '\n';
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
