#include "persistence/CinemaDatabase.h"
#include "shared/helpers/DateTimeHelper.h"

#include <algorithm>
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

void execute(const ScreeningRepository& repository, const Query& query, bool indexed,
             LinkedList<const Screening*>& result)
{
    if (indexed) repository.filter(query.date, query.film, query.room, result);
    else repository.filterSequential(query.date, query.film, query.room, result);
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

double measure(const ScreeningRepository& repository, const Query& query, bool indexed, int repetitions)
{
    const auto once = [&] {
        LinkedList<const Screening*> records;
        execute(repository, query, indexed, records);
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
              << ",secondary_logical_pointer_bytes=" << 3 * repository.size() * sizeof(const Screening*) << '\n'
              << "query,matches,index_candidates,scan_records,index_us,seq_scan_us,speedup\n";
    for (const Query& query : queries) {
        LinkedList<const Screening*> indexed, scanned;
        execute(repository, query, true, indexed);
        execute(repository, query, false, scanned);
        if (sorted(indexed) != sorted(scanned)) throw std::runtime_error("Index/scan results differ");
        // Median of five batches; alternate execution order to reduce warm-cache bias.
        std::vector<double> indexTimes, scanTimes;
        for (int pass = 0; pass < 5; ++pass) {
            if (pass % 2 == 0) {
                indexTimes.push_back(measure(repository, query, true, repetitions));
                scanTimes.push_back(measure(repository, query, false, repetitions));
            } else {
                scanTimes.push_back(measure(repository, query, false, repetitions));
                indexTimes.push_back(measure(repository, query, true, repetitions));
            }
        }
        std::sort(indexTimes.begin(), indexTimes.end());
        std::sort(scanTimes.begin(), scanTimes.end());
        std::cout << query.name << ',' << indexed.size() << ',' << candidates(repository, query)
                  << ',' << repository.size() << ',' << indexTimes[2] << ',' << scanTimes[2]
                  << ',' << scanTimes[2] / indexTimes[2] << '\n';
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
            if (data.load() != CinemaDatabase::LoadResult::Loaded) throw std::runtime_error("Dataset not loaded");
            run(data.screenings, repetitions);
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
