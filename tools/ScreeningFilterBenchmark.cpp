#include "persistence/CinemaDatabase.h"
#include "shared/helpers/DateTimeHelper.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
using Clock = std::chrono::steady_clock;
volatile std::size_t consumed = 0;

struct Query {
    const char* name;
    std::string date;
    EntityId film = 0;
    EntityId room = 0;
};

int number(const char* text, int minimum, int maximum)
{
    const std::string value(text);
    int parsed = 0;
    const auto result = std::from_chars(value.data(), value.data() + value.size(), parsed);
    if (result.ec != std::errc{} || result.ptr != value.data() + value.size()
        || parsed < minimum || parsed > maximum) throw std::invalid_argument("Numeric argument out of range");
    return parsed;
}

void execute(const ScreeningRepository& repository, const Query& query, int method,
             LinkedList<const Screening*>& result)
{
    if (method == 1) repository.filter(query.date, query.film, query.room, result);
    else if (method == 0) repository.filterSequential(query.date, query.film, query.room, result);
    else {
        LinkedList<const Screening*> found;
        for (const Screening& screening : repository)
            if ((query.date.empty() || screening.startTime().compare(0, 10, query.date) == 0)
                && (query.film == 0 || screening.filmId() == query.film)
                && (query.room == 0 || screening.auditoriumId() == query.room))
                found.pushBack(&screening);
        result.swap(found);
    }
}

std::vector<const Screening*> sorted(const LinkedList<const Screening*>& records)
{
    std::vector<const Screening*> result;
    for (const Screening* record : records) result.push_back(record);
    std::sort(result.begin(), result.end(), [](const Screening* a, const Screening* b) {
        return a->id() < b->id();
    });
    return result;
}

double measure(const ScreeningRepository& repository, const Query& query, int method, int repetitions)
{
    const auto once = [&] {
        LinkedList<const Screening*> records;
        execute(repository, query, method, records);
        std::size_t sum = 0;
        for (const Screening* record : records) sum += static_cast<std::size_t>(record->id());
        consumed += sum;
    };
    for (int i = 0; i < 5; ++i) once();
    const auto start = Clock::now();
    for (int i = 0; i < repetitions; ++i) once();
    return std::chrono::duration<double, std::micro>(Clock::now() - start).count() / repetitions;
}

std::size_t candidates(const ScreeningRepository& repository, const Query& query)
{
    std::size_t dates = 0, films = 0, rooms = 0;
    LinkedList<const Screening*> records;
    repository.list(records);
    for (const Screening* value : records) {
        const Screening& record = *value;
        dates += record.startTime().compare(0, 10, query.date) == 0;
        films += record.filmId() == query.film;
        rooms += record.auditoriumId() == query.room;
    }
    std::size_t count = repository.size();
    if (!query.date.empty()) count = std::min(count, dates);
    if (query.film != 0) count = std::min(count, films);
    if (query.room != 0) count = std::min(count, rooms);
    return count;
}

double build(const ScreeningRepository& source, bool indexed)
{
    Repository<Screening> plain;
    ScreeningRepository withIndex;
    IRepository<Screening>& repository = indexed ? static_cast<IRepository<Screening>&>(withIndex) : plain;
    LinkedList<const Screening*> records;
    source.list(records);
    const auto start = Clock::now();
    for (const Screening* record : records)
        if (!repository.insert(*record)) throw std::runtime_error("Duplicate benchmark ID");
    const double ms = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    consumed += repository.size();
    return ms; // Destruction is outside insertion timing.
}

std::array<double, 3> writeCosts(const ScreeningRepository& source, bool indexed)
{
    Repository<Screening> plain;
    ScreeningRepository withIndex;
    IRepository<Screening>& store = indexed ? static_cast<IRepository<Screening>&>(withIndex) : plain;
    for (const Screening& screening : source) store.insert(screening);
    std::vector<Screening> candidates, updates;
    EntityId id = store.nextId();
    for (const Screening& screening : source) {
        if (candidates.size() == 100) break;
        candidates.emplace_back(id, screening.film(), screening.auditorium(),
                                screening.startTime(), screening.ticketPrice());
        const auto nextDay = date_time::addMinutes(date_time::toMinutes(screening.startTime()), 1440);
        updates.emplace_back(id++, screening.film(), screening.auditorium(),
                             date_time::fromMinutes(nextDay), screening.ticketPrice());
    }
    std::array<double, 3> elapsed;
    for (int operation = 0; operation < 3; ++operation) {
        const auto start = Clock::now();
        for (std::size_t i = 0; i < candidates.size(); ++i) {
            bool saved;
            if (operation == 0) saved = store.insert(candidates[i]);
            else if (operation == 1) saved = store.update(updates[i].id(), updates[i]);
            else saved = store.erase(candidates[i].id());
            if (!saved) throw std::runtime_error("Benchmark write failed");
        }
        elapsed[operation] = std::chrono::duration<double, std::micro>(Clock::now() - start).count()
            / candidates.size();
    }
    return elapsed;
}

void run(const ScreeningRepository& repository, int repetitions)
{
    if (repository.empty()) throw std::invalid_argument("Benchmark requires screenings");
    std::vector<double> indexedBuild, plainBuild;
    for (int pass = 0; pass < 5; ++pass) {
        if (pass % 2 == 0) {
            indexedBuild.push_back(build(repository, true));
            plainBuild.push_back(build(repository, false));
        } else {
            plainBuild.push_back(build(repository, false));
            indexedBuild.push_back(build(repository, true));
        }
    }
    std::sort(indexedBuild.begin(), indexedBuild.end());
    std::sort(plainBuild.begin(), plainBuild.end());
    LinkedList<const Screening*> records;
    repository.list(records);
    const Screening& first = **records.begin();
    const std::string date = first.startTime().substr(0, 10);
    const EntityId film = first.filmId(), room = first.auditoriumId();
    const Query queries[] = {
        {"date", date}, {"film", "", film}, {"room", "", 0, room},
        {"date_film", date, film}, {"date_room", date, 0, room},
        {"film_room", "", film, room}, {"date_film_room", date, film, room},
        {"missing_date", "0001-01-01"}, {"missing_film", date, 9999999, room},
        {"missing_room", date, film, 9999999}, {"all", ""}
    };
    std::cout << std::fixed << std::setprecision(3)
              << "# screenings=" << repository.size() << ",repetitions=" << repetitions << '\n'
              << "# date=" << date << ",film=" << film << ",room=" << room << '\n'
              << "# load_id_and_secondary_ms=" << indexedBuild[2]
              << ",load_id_only_ms=" << plainBuild[2]
              << ",secondary_logical_pointer_bytes=" << 3 * repository.size() * sizeof(const Screening*) << '\n';
    std::array<std::vector<double>, 3> indexedWrites, plainWrites;
    for (int batch = 0; batch < 5; ++batch) {
        std::array<double, 3> withIndex, idOnly;
        if (batch % 2 == 0) {
            withIndex = writeCosts(repository, true);
            idOnly = writeCosts(repository, false);
        } else {
            idOnly = writeCosts(repository, false);
            withIndex = writeCosts(repository, true);
        }
        for (int operation = 0; operation < 3; ++operation) {
            indexedWrites[operation].push_back(withIndex[operation]);
            plainWrites[operation].push_back(idOnly[operation]);
        }
    }
    const char* operations[] = {"insert", "update", "erase"};
    for (int operation = 0; operation < 3; ++operation) {
        std::sort(indexedWrites[operation].begin(), indexedWrites[operation].end());
        std::sort(plainWrites[operation].begin(), plainWrites[operation].end());
        std::cout << "# " << operations[operation] << "_with_index_us=" << indexedWrites[operation][2]
                  << ",id_only_us=" << plainWrites[operation][2] << '\n';
    }
    std::cout << "query,matches,index_candidates,scan_records,index_us,snapshot_scan_us,direct_scan_us,direct_speedup\n";
    for (const Query& query : queries) {
        LinkedList<const Screening*> indexed, scanned, direct;
        execute(repository, query, true, indexed);
        execute(repository, query, false, scanned);
        execute(repository, query, 2, direct);
        if (sorted(indexed) != sorted(scanned)) throw std::runtime_error("Index/scan results differ");
        if (sorted(indexed) != sorted(direct)) throw std::runtime_error("Index/direct scan results differ");
        // Median of five batches; alternate execution order to reduce warm-cache bias.
        std::vector<double> indexTimes, scanTimes, directTimes;
        for (int pass = 0; pass < 5; ++pass) {
            if (pass % 2 == 0) {
                indexTimes.push_back(measure(repository, query, true, repetitions));
                directTimes.push_back(measure(repository, query, 2, repetitions));
                scanTimes.push_back(measure(repository, query, false, repetitions));
            } else {
                directTimes.push_back(measure(repository, query, 2, repetitions));
                scanTimes.push_back(measure(repository, query, false, repetitions));
                indexTimes.push_back(measure(repository, query, true, repetitions));
            }
        }
        std::sort(indexTimes.begin(), indexTimes.end());
        std::sort(scanTimes.begin(), scanTimes.end());
        std::sort(directTimes.begin(), directTimes.end());
        std::cout << query.name << ',' << indexed.size() << ',' << candidates(repository, query)
                  << ',' << repository.size() << ',' << indexTimes[2] << ',' << scanTimes[2]
                  << ',' << directTimes[2] << ',' << directTimes[2] / indexTimes[2] << '\n';
    }
    std::cerr << "Index/scan pointer sets verified; checksum=" << consumed << '\n';
}
}

int main(int argc, char** argv)
{
    try {
        if (argc >= 2 && std::string(argv[1]) == "--synthetic") {
            if (argc < 3 || argc > 4) throw std::invalid_argument("Usage: --synthetic screening-count [repetitions]");
            const int count = number(argv[2], 1000, 1000000);
            const int repetitions = argc == 4 ? number(argv[3], 1, 100000) : 100;
            std::vector<Film> films;
            std::vector<Auditorium> rooms;
            films.reserve(1000);
            rooms.reserve(20);
            for (int i = 1; i <= 1000; ++i) films.emplace_back(i, "Film " + std::to_string(i), 90);
            for (int i = 1; i <= 20; ++i) rooms.emplace_back(i, "Room " + std::to_string(i), 10, 10);
            ScreeningRepository repository;
            const auto start = date_time::toMinutes("2026-11-29 00:00");
            for (int i = 0; i < count; ++i) {
                // 20 rooms, 10 non-overlapping two-hour slots/day, 1,000 rotating films.
                const auto time = start + (i / 200) * 1440 + ((i / 20) % 10) * 120;
                repository.insert(Screening(i + 1, films[(i * 37 + i / 200) % 1000], rooms[i % 20],
                                            date_time::fromMinutes(time), 50000));
            }
            run(repository, repetitions);
        } else {
            if (argc < 2 || argc > 3) throw std::invalid_argument("Usage: ScreeningFilterBenchmark data-directory [repetitions]");
            const int repetitions = argc == 3 ? number(argv[2], 1, 100000) : 200;
            CinemaDatabase data(argv[1]);
            const auto begin = Clock::now();
            if (data.load() != CinemaDatabase::LoadResult::Loaded) throw std::runtime_error("Dataset not loaded");
            std::cout << "# full_load_validate_index_ms="
                      << std::chrono::duration<double, std::milli>(Clock::now() - begin).count() << '\n';
            run(data.screenings, repetitions);
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
