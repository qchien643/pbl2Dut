#include "persistence/CinemaDatabase.h"
#include "services/CatalogService.h"
#include "services/TicketService.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
using Clock = std::chrono::steady_clock;
volatile std::size_t consumed = 0;

void require(bool condition) {
    if (!condition) throw std::runtime_error("Ticket benchmark result mismatch");
}

double median(std::vector<double> values) {
    std::sort(values.begin(), values.end());
    return values[values.size() / 2];
}

template <typename Function>
double measure(Function function, int repetitions) {
    for (int i = 0; i < 5; ++i) consumed += function();
    const auto start = Clock::now();
    for (int i = 0; i < repetitions; ++i) consumed += function();
    return std::chrono::duration<double, std::micro>(Clock::now() - start).count() / repetitions;
}

bool scanSold(const TicketRepository& tickets, EntityId screening, EntityId seat) {
    for (const Ticket& ticket : tickets)
        if (ticket.screeningId() == screening && ticket.seatId() == seat) return true;
    return false;
}

std::unique_ptr<SeatMap> scanMap(const CinemaDatabase& data, const Screening& screening) {
    auto result = CatalogService::makeRoomSeatMap(screening.auditorium(), data.seats);
    for (const Ticket& ticket : data.tickets) {
        if (ticket.screeningId() != screening.id()) continue;
        SeatStatus& cell = seatMapCell(*result, ticket.seat());
        require(!cell.sold);
        cell.sold = true;
    }
    return result;
}

std::size_t soldCount(const SeatMap& map) {
    std::size_t count = 0;
    for (std::size_t row = 0; row < map.rows(); ++row)
        for (std::size_t column = 0; column < map.columns(); ++column)
            count += map.at(row, column).sold;
    return count;
}

template <typename Store>
std::array<double, 4> storageCosts(const CinemaDatabase& source) {
    Store store;
    const auto start = Clock::now();
    for (const Ticket& ticket : source.tickets) require(store.insert(ticket));
    std::array<double, 4> result{};
    result[0] = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    const Screening& original = *source.screenings.begin();
    const Screening extra(source.screenings.nextId(), original.film(), original.auditorium(),
                          original.startTime(), original.ticketPrice());
    std::vector<Ticket> candidates, updates;
    EntityId id = store.nextId();
    for (const Seat& seat : source.seats) {
        if (seat.auditoriumId() != extra.auditoriumId()) continue;
        candidates.emplace_back(id, extra, seat, "2000-01-01 00:00", 50000);
        updates.emplace_back(id++, extra, seat, "2000-01-01 00:01", 60000);
    }
    require(!candidates.empty());
    for (int operation = 0; operation < 3; ++operation) {
        const auto begin = Clock::now();
        for (std::size_t i = 0; i < candidates.size(); ++i) {
            if (operation == 0) require(store.insert(candidates[i]));
            else if (operation == 1) require(store.update(updates[i].id(), updates[i]));
            else require(store.erase(candidates[i].id()));
        }
        result[operation + 1] = std::chrono::duration<double, std::micro>(Clock::now() - begin).count()
            / candidates.size();
    }
    consumed += store.size();
    return result;
}
}

int main(int argc, char** argv) {
    try {
        if (argc < 2 || argc > 3) throw std::invalid_argument("Usage: TicketIndexBenchmark data-directory [repetitions]");
        const std::string input = argc == 3 ? argv[2] : "100";
        std::size_t parsed = 0;
        const int repetitions = std::stoi(input, &parsed);
        if (parsed != input.size() || repetitions < 1 || repetitions > 100000)
            throw std::invalid_argument("Repetitions must be 1..100000");
        const auto start = Clock::now();
        CinemaDatabase data(argv[1]);
        require(data.load() == CinemaDatabase::LoadResult::Loaded);
        const double loadMs = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        require(!data.tickets.empty() && !data.screenings.empty());
        TicketService service(data.seats, data.screenings, data.tickets);
        std::vector<std::pair<std::size_t, const Screening*>> counts;
        std::size_t indexedCount = 0;
        for (const Screening& screening : data.screenings) {
            LinkedList<const Ticket*> found;
            data.tickets.listByScreening(screening.id(), found);
            indexedCount += found.size();
            counts.push_back({found.size(), &screening});
        }
        require(indexedCount == data.tickets.size());
        std::sort(counts.begin(), counts.end(), [](const auto& a, const auto& b) {
            return a.first != b.first ? a.first < b.first : a.second->id() < b.second->id();
        });
        std::cout << std::fixed << std::setprecision(3)
                  << "# full_load_validate_index_ms=" << loadMs << ",tickets=" << data.tickets.size()
                  << ",logical_index_pointer_bytes=" << data.tickets.size() * sizeof(const Ticket*) << '\n';
        std::array<std::vector<double>, 4> indexed, plain;
        for (int batch = 0; batch < 5; ++batch) {
            std::array<double, 4> a, b;
            if (batch % 2 == 0) {
                a = storageCosts<TicketRepository>(data);
                b = storageCosts<Repository<Ticket>>(data);
            } else {
                b = storageCosts<Repository<Ticket>>(data);
                a = storageCosts<TicketRepository>(data);
            }
            for (int operation = 0; operation < 4; ++operation) {
                indexed[operation].push_back(a[operation]);
                plain[operation].push_back(b[operation]);
            }
        }
        const char* metrics[] = {"build_ms", "insert_us", "update_us", "erase_us"};
        for (int i = 0; i < 4; ++i)
            std::cout << "# " << metrics[i] << "_indexed=" << median(indexed[i])
                      << ",id_only=" << median(plain[i]) << '\n';
        std::cout << "operation,screening_id,sold_seats,index_us,direct_scan_us,speedup\n";
        for (std::size_t sample : {std::size_t(0), counts.size() / 2, counts.size() - 1}) {
            const Screening& screening = *counts[sample].second;
            auto expected = scanMap(data, screening);
            auto actual = service.seatMap(screening.id());
            for (std::size_t row = 0; row < actual->rows(); ++row)
                for (std::size_t column = 0; column < actual->columns(); ++column) {
                    require(actual->at(row, column).seatId == expected->at(row, column).seatId);
                    require(actual->at(row, column).sold == expected->at(row, column).sold);
                }
            const EntityId seat = actual->at(0, 0).seatId;
            require(data.tickets.isSeatSold(screening.id(), seat) == scanSold(data.tickets, screening.id(), seat));
            require(!data.tickets.isSeatSold(screening.id(), data.seats.nextId()));
            for (int operation = 0; operation < 3; ++operation) {
                const EntityId queriedSeat = operation == 1 ? data.seats.nextId() : seat;
                const auto indexedQuery = [&]() -> std::size_t {
                    if (operation == 2) return soldCount(*service.seatMap(screening.id()));
                    return data.tickets.isSeatSold(screening.id(), queriedSeat);
                };
                const auto directQuery = [&]() -> std::size_t {
                    if (operation == 2) return soldCount(*scanMap(data, screening));
                    return scanSold(data.tickets, screening.id(), queriedSeat);
                };
                std::vector<double> a, b;
                for (int batch = 0; batch < 5; ++batch) {
                    if (batch % 2 == 0) {
                        a.push_back(measure(indexedQuery, repetitions));
                        b.push_back(measure(directQuery, repetitions));
                    } else {
                        b.push_back(measure(directQuery, repetitions));
                        a.push_back(measure(indexedQuery, repetitions));
                    }
                }
                const char* names[] = {"seat_lookup", "missing_seat", "seat_map"};
                std::cout << names[operation] << ',' << screening.id() << ',' << counts[sample].first
                          << ',' << median(a) << ',' << median(b) << ',' << median(b) / median(a) << '\n';
            }
        }
        std::cerr << "Index/direct scan results verified; checksum=" << consumed << '\n';
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
