#ifdef NDEBUG
#undef NDEBUG
#endif

#include "repositories/AuditoriumRepository.h"
#include "repositories/FilmRepository.h"
#include "repositories/ScreeningRepository.h"
#include "repositories/SeatRepository.h"
#include "repositories/RoomStorage.h"
#include "services/CatalogService.h"
#include "shared/errors/ApplicationError.h"
#include "services/ScreeningService.h"
#include "services/TicketService.h"
#include "shared/helpers/DateTimeHelper.h"
#include "services/SeatMap.h"

#include <cassert>
#include <chrono>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <limits>
#include <new>
#include <sstream>

int allocationsBeforeFailure = -1;

void* operator new(std::size_t size) {
    if (allocationsBeforeFailure == 0) {
        throw std::bad_alloc();
    }
    if (allocationsBeforeFailure > 0) {
        --allocationsBeforeFailure;
    }
    if (void* memory = std::malloc(size == 0 ? 1 : size)) {
        return memory;
    }
    throw std::bad_alloc();
}

void operator delete(void* memory) noexcept { std::free(memory); }
void operator delete(void* memory, std::size_t) noexcept { std::free(memory); }
void* operator new[](std::size_t size) { return ::operator new(size); }
void operator delete[](void* memory) noexcept { ::operator delete(memory); }
void operator delete[](void* memory, std::size_t) noexcept { ::operator delete(memory); }

const char* currentTime = "2026-10-19 10:00";
std::string fakeClock() { return currentTime; }

template <typename Exception = std::invalid_argument, typename Function>
void expectThrow(Function function) {
    bool threw = false;
    try {
        function();
    } catch (const Exception&) {
        threw = true;
    }
    assert(threw);
}

struct Fixture {
    FilmRepository films;
    AuditoriumRepository rooms;
    SeatRepository seats;
    ScreeningRepository screenings;
    TicketRepository tickets;
    RoomStorage roomStorage{rooms, seats, tickets};
    CatalogService catalog{films, rooms, seats, screenings, roomStorage};
    ScreeningService schedule{films, rooms, screenings, tickets, fakeClock};
    TicketService sales{seats, screenings, tickets, fakeClock};

    Fixture() {
        currentTime = "2026-10-19 10:00";
        assert(catalog.addFilm("Film", 120) == 1);
        assert(catalog.addRoom("Room", 3, 4) == 1);
        assert(catalog.addRoom("Other room", 1, 2) == 2);
    }

    void markSaved() {
        films.markSaved();
        rooms.markSaved();
        seats.markSaved();
        screenings.markSaved();
        tickets.markSaved();
    }
};

void testCatalog() { // FR-FILM-*, FR-ROOM-*, SAT-01, SAT-13.
    Fixture f;
    assert(f.seats.size() == 14);
    auto map = f.catalog.seatMap(1);
    assert(map->rows() == 3 && map->columns() == 4);
    for (std::size_t row = 0; row < 3; ++row) {
        for (std::size_t column = 0; column < 4; ++column) {
            const auto& cell = map->at(row, column);
            const auto* seat = f.seats.findById(cell.seatId);
            assert(seat && seat->rowNumber() == static_cast<std::int64_t>(row + 1));
            assert(seat->seatNumber() == static_cast<std::int64_t>(column + 1) && !cell.sold);
        }
    }
    f.markSaved();
    expectThrow<ApplicationError>([&] { f.catalog.addRoom("", 3, 4); });
    expectThrow([&] { f.catalog.addRoom("Invalid", 0, 4); });
    expectThrow<std::overflow_error>([&] {
        f.catalog.addRoom("Too large", std::numeric_limits<std::int64_t>::max(), 2);
    });
    expectThrow<ApplicationError>([&] { f.catalog.addFilm(" ", 10); });
    expectThrow([&] { f.catalog.updateFilm(1, "Film", -1); });
    expectThrow<ApplicationError>([&] { f.catalog.eraseFilm(999); });
    expectThrow<ApplicationError>([&] { f.catalog.updateRoom(999, "X", 1, 1); });
    expectThrow([&] { f.catalog.room(0); });
    assert(!f.rooms.isDirty() && !f.seats.isDirty() && !f.films.isDirty());

    f.catalog.updateRoom(2, "Resized", 2, 2);
    assert(f.seats.size() == 16 && f.catalog.room(2).capacity() == 4);
    assert(!f.seats.findById(13) && !f.seats.findById(14));
    assert(f.catalog.seatMap(2)->at(1, 1).seatId == 18);
    assert(f.catalog.seatMap(1)->at(0, 0).seatId == 1);
    f.catalog.eraseRoom(2);
    assert(f.seats.size() == 12 && f.seats.nextId() == 19);
    assert(f.catalog.addRoom("New room", 1, 1) == 3);
    assert(f.catalog.seatMap(3)->at(0, 0).seatId == 19);
    f.catalog.updateFilm(1, "Renamed", 90);
    assert(f.catalog.film(1).durationMinutes() == 90);
    const auto otherFilm = f.catalog.addFilm("Another", 80);
    LinkedList<Film> films;
    f.catalog.films("name", films);
    assert(films.size() == 1 && (*films.begin()).id() == 1);
    f.catalog.films("", films);
    assert(films.size() == 2);
    f.catalog.films("Not found", films);
    assert(films.empty());
    LinkedList<Auditorium> rooms;
    f.catalog.rooms(rooms);
    assert(rooms.size() == 2);
    f.catalog.rooms(rooms);
    assert(rooms.size() == 2);
    f.catalog.eraseFilm(otherFilm);
    f.schedule.add(1, 1, "2026-11-01 18:00", 80000);
    f.markSaved();
    expectThrow<ApplicationError>([&] { f.catalog.eraseFilm(1); });
    expectThrow<ApplicationError>([&] { f.catalog.updateFilm(1, "Changed", 100); });
    expectThrow<ApplicationError>([&] { f.catalog.updateRoom(1, "Changed", 3, 4); });
    expectThrow<ApplicationError>([&] { f.catalog.eraseRoom(1); });
    assert(!f.films.isDirty() && !f.rooms.isDirty() && !f.seats.isDirty());
    f.catalog.updateFilm(1, "Allowed rename", 90);
    assert(f.catalog.film(1).title() == "Allowed rename");
}

void testCatalogNameUniqueness() {
    Fixture f;
    const EntityId otherFilm = f.catalog.addFilm("Another", 90);
    const Seat* originalSeat = f.seats.findById(13);
    f.markSaved();
    for (const char* title : {"Film", " Film "}) {
        expectThrow<ApplicationError>([&] { f.catalog.addFilm(title, 90); });
        expectThrow<ApplicationError>([&] { f.catalog.updateFilm(otherFilm, title, 90); });
    }
    for (const char* name : {"Room", " Room "}) {
        expectThrow<ApplicationError>([&] { f.catalog.addRoom(name, 1, 1); });
        expectThrow<ApplicationError>([&] { f.catalog.updateRoom(2, name, 2, 2); });
    }
    assert(f.films.size() == 2 && f.films.nextId() == 3);
    assert(f.catalog.film(otherFilm).title() == "Another");
    assert(f.rooms.size() == 2 && f.rooms.nextId() == 3);
    assert(f.catalog.room(2).name() == "Other room" && f.catalog.room(2).capacity() == 2);
    assert(f.seats.size() == 14 && f.seats.nextId() == 15);
    assert(f.seats.findById(13) == originalSeat);
    assert(!f.films.isDirty() && !f.rooms.isDirty() && !f.seats.isDirty());

    // Updating the same record does not count its own name as a duplicate.
    f.catalog.updateFilm(1, " Film ", 120);
    f.catalog.updateRoom(2, " Other room ", 1, 2);
    assert(f.catalog.film(1).title() == "Film");
    assert(f.catalog.room(2).name() == "Other room");
    assert(f.catalog.addFilm("film", 90) == 3);
    assert(f.catalog.addRoom("room", 1, 1) == 3);
    f.catalog.updateFilm(otherFilm, "Another renamed", 90);
    f.catalog.updateRoom(3, "New room name", 1, 1);

    // Name checks must not weaken existing guards or rewrite ticket history.
    const EntityId showId = f.schedule.add(1, 1, "2026-11-01 18:00", 80000);
    const EntityId ticketId = f.sales.sell(showId, 1, true);
    const Film* film = f.films.findById(1);
    const Screening* show = f.screenings.findById(showId);
    f.catalog.updateFilm(1, "Scheduled rename", 120);
    assert(f.films.findById(1) == film && &show->film() == film);
    assert(f.sales.find(ticketId).sale.film.title() == "Scheduled rename");
    f.markSaved();
    expectThrow<ApplicationError>([&] { f.catalog.updateFilm(1, "Another renamed", 120); });
    expectThrow<ApplicationError>([&] { f.catalog.updateFilm(1, "Unique film", 100); });
    expectThrow<ApplicationError>([&] { f.catalog.updateRoom(1, "Unique room", 3, 4); });
    expectThrow<ApplicationError>([&] { f.schedule.update(showId, 1, 1, "2026-11-02 18:00", 90000); });
    expectThrow<ApplicationError>([&] { f.catalog.eraseFilm(1); });
    expectThrow<ApplicationError>([&] { f.catalog.eraseRoom(1); });
    expectThrow<ApplicationError>([&] { f.schedule.erase(showId); });
    assert(f.catalog.film(1).title() == "Scheduled rename");
    assert(f.catalog.film(1).durationMinutes() == 120 && f.catalog.room(1).name() == "Room");
    assert(f.sales.find(ticketId).ticket.unitPrice() == 80000);
    assert(f.sales.revenue("2026-10-19").amount == 80000);
    assert(!f.films.isDirty() && !f.rooms.isDirty() && !f.seats.isDirty());
    assert(!f.screenings.isDirty() && !f.tickets.isDirty());
}

void testDeletionPolicy() {
    Fixture f;
    f.catalog.addRoom("Third room", 1, 1);
    const EntityId firstShow = f.schedule.add(1, 1, "2026-11-01 18:00", 80000);
    const EntityId thirdRoomShow = f.schedule.add(1, 3, "2026-11-01 18:00", 90000);
    f.sales.sell(firstShow, 1, true);
    f.sales.sell(thirdRoomShow, 15, true);
    const Film* film = f.films.findById(1);
    const Auditorium* room = f.rooms.findById(1);
    const Screening* show = f.screenings.findById(firstShow);
    const Ticket* ticket = f.tickets.findById(1);
    const Seat* originalSeats[15];
    for (EntityId id = 1; id <= 15; ++id) {
        originalSeats[id - 1] = f.seats.findById(id);
    }
    f.markSaved();

    // History remains protected, not just future screenings.
    currentTime = "2026-11-02 10:00";
    expectThrow<ApplicationError>([&] { f.catalog.eraseFilm(1); });
    expectThrow<ApplicationError>([&] { f.catalog.eraseRoom(1); });
    expectThrow<ApplicationError>([&] { f.schedule.erase(firstShow); });
    for (EntityId id : {EntityId(0), EntityId(-1)}) {
        expectThrow([&] { f.catalog.eraseFilm(id); });
        expectThrow([&] { f.catalog.eraseRoom(id); });
        expectThrow([&] { f.schedule.erase(id); });
    }
    expectThrow<ApplicationError>([&] { f.catalog.eraseFilm(999); });
    expectThrow<ApplicationError>([&] { f.catalog.eraseRoom(999); });
    expectThrow<ApplicationError>([&] { f.schedule.erase(999); });
    assert(f.films.findById(1) == film && f.rooms.findById(1) == room);
    assert(f.screenings.findById(firstShow) == show && f.tickets.findById(1) == ticket);
    assert(f.films.size() == 1 && f.rooms.size() == 3 && f.seats.size() == 15);
    assert(f.screenings.size() == 2 && f.tickets.size() == 2);
    assert(!f.films.isDirty() && !f.rooms.isDirty() && !f.seats.isDirty());
    assert(!f.screenings.isDirty() && !f.tickets.isDirty());

    // Collect pointers before mutation: allocation failure must not delete anything.
    allocationsBeforeFailure = 0;
    expectThrow<std::bad_alloc>([&] { f.catalog.eraseRoom(2); });
    allocationsBeforeFailure = -1;
    assert(f.rooms.findById(2) && f.seats.findById(13) && f.seats.findById(14));
    assert(!f.rooms.isDirty() && !f.seats.isDirty());
    // Delete the middle room without rebuilding unrelated seats.
    f.catalog.eraseRoom(2);
    assert(f.rooms.findById(2) == nullptr);
    assert(f.seats.findById(13) == nullptr && f.seats.findById(14) == nullptr);
    assert(f.rooms.size() == 2 && f.seats.size() == 13 && f.seats.nextId() == 16);
    assert(f.rooms.isDirty() && f.seats.isDirty());
    assert(!f.films.isDirty() && !f.screenings.isDirty() && !f.tickets.isDirty());
    for (EntityId id = 1; id <= 15; ++id) {
        if (id != 13 && id != 14) {
            assert(f.seats.findById(id) == originalSeats[id - 1]);
        }
    }
    for (const Ticket& stored : f.tickets) {
        assert(&stored.seat() == f.seats.findById(stored.seatId()));
        assert(&stored.screening() == f.screenings.findById(stored.screeningId()));
    }
    assert(f.sales.revenue("2026-10-19").amount == 170000);

    Fixture unsold;
    const EntityId unsoldShow = unsold.schedule.add(1, 1, "2026-11-01 18:00", 80000);
    unsold.markSaved();
    expectThrow<ApplicationError>([&] { unsold.catalog.eraseFilm(1); });
    expectThrow<ApplicationError>([&] { unsold.catalog.eraseRoom(1); });
    assert(!unsold.films.isDirty() && !unsold.rooms.isDirty() && !unsold.seats.isDirty());
    currentTime = "2026-11-02 10:00";
    unsold.schedule.erase(unsoldShow); // An unsold historical screening may be deleted.
    assert(unsold.screenings.empty() && unsold.screenings.isDirty());
    assert(unsold.films.findById(1) && unsold.rooms.findById(1) && unsold.seats.size() == 14);
    unsold.catalog.eraseFilm(1);
    unsold.catalog.eraseRoom(1); // Delete head nodes; keep the other room and its seats.
    assert(unsold.films.empty() && unsold.rooms.size() == 1 && unsold.seats.size() == 2);
    assert(unsold.rooms.findById(2) && unsold.seats.findById(13) && unsold.seats.findById(14));
    unsold.catalog.eraseRoom(2); // Delete the remaining tail nodes.
    assert(unsold.rooms.empty() && unsold.seats.empty());
}

void testSoftDeletion() {
    Fixture f;
    const EntityId screeningId = f.schedule.add(1, 1, "2026-11-01 18:00", 80000);
    const EntityId ticketId = f.sales.sell(screeningId, 1, true);
    const Film* film = f.films.findById(1);
    const Auditorium* room = f.rooms.findById(1);
    const Seat* seat = f.seats.findById(1);
    const Screening* screening = f.screenings.findById(screeningId);
    const Ticket* ticket = f.tickets.findById(ticketId);
    f.markSaved();
    f.catalog.softDeleteFilm(1);
    f.catalog.softDeleteRoom(1);
    assert(film == f.films.findById(1) && film->isDeleted());
    assert(room == f.rooms.findById(1) && room->isDeleted());
    assert(f.seats.findById(1) == seat && f.seats.size() == 14 && !f.seats.isDirty());
    assert(f.screenings.findById(screeningId) == screening && !f.screenings.isDirty());
    assert(f.tickets.findById(ticketId) == ticket && &ticket->seat() == seat && !f.tickets.isDirty());
    assert(f.films.size() == 1 && f.films.nextId() == 2);
    assert(f.rooms.size() == 2 && f.rooms.nextId() == 3);
    assert(f.films.isDirty() && f.rooms.isDirty());
    LinkedList<Film> films;
    f.catalog.films("Film", films);
    assert(films.empty());
    f.catalog.films("Film", films, true);
    assert(films.size() == 1 && (*films.begin()).isDeleted());
    f.catalog.films("", films);
    assert(films.empty());
    LinkedList<const Film*> indexed;
    f.films.searchTitle("Film", indexed);
    assert(indexed.size() == 1 && *indexed.begin() == film);
    assert(f.films.titleExistsExact("Film"));
    LinkedList<Auditorium> rooms;
    f.catalog.rooms(rooms);
    assert(rooms.size() == 1);
    f.catalog.rooms(rooms, true);
    assert(rooms.size() == 2);
    LinkedList<Screening> screenings;
    f.schedule.list("2026-11-01", 1, 1, true, screenings);
    assert(screenings.size() == 1);
    assert(f.sales.find(ticketId).sale.film.isDeleted());
    assert(f.sales.seatMap(screeningId)->at(0, 0).sold);
    assert(f.catalog.seatMap(1)->at(0, 0).seatId == 1);
    assert(f.sales.revenue("2026-10-19").amount == 80000);
    LinkedList<TicketDetails> daily;
    f.sales.listBySaleDate("2026-10-19", daily);
    assert(daily.size() == 1);
    assert(f.sales.sell(screeningId, 2, true) == 2);
    expectThrow<ApplicationError>([&] { f.sales.sell(screeningId, 1, true); });
    expectThrow<ApplicationError>([&] { f.schedule.erase(screeningId); });
    expectThrow<ApplicationError>([&] { f.schedule.update(screeningId, 1, 1, "2026-11-01 21:00", 90000); });
    expectThrow<ApplicationError>([&] { f.catalog.eraseFilm(1); });
    expectThrow<ApplicationError>([&] { f.catalog.eraseRoom(1); });
    expectThrow<ApplicationError>([&] { f.catalog.addFilm(" Film ", 90); });
    expectThrow<ApplicationError>([&] { f.catalog.addRoom("Room", 1, 1); });
    expectThrow<ApplicationError>([&] { f.catalog.updateFilm(1, "Film", 90); });
    expectThrow<ApplicationError>([&] { f.catalog.updateRoom(1, "Room", 3, 4); });
    f.catalog.updateFilm(1, "Renamed", 120);
    assert(film->isDeleted() && film->title() == "Renamed");
    f.catalog.softDeleteRoom(2);
    f.catalog.updateRoom(2, "Still deleted", 1, 2);
    assert(f.catalog.room(2).isDeleted());
    const EntityId shortTitle = f.catalog.addFilm("Up", 90);
    f.catalog.softDeleteFilm(shortTitle);
    expectThrow<ApplicationError>([&] { f.catalog.addFilm("Up", 90); });
    f.catalog.updateFilm(shortTitle, "Up", 91);
    assert(f.catalog.film(shortTitle).isDeleted());
    f.markSaved();
    allocationsBeforeFailure = 0;
    f.catalog.softDeleteFilm(1);
    f.catalog.softDeleteRoom(1);
    allocationsBeforeFailure = -1;
    assert(!f.films.isDirty() && !f.rooms.isDirty());
    expectThrow([&] { f.catalog.softDeleteFilm(0); });
    expectThrow<ApplicationError>([&] { f.catalog.softDeleteFilm(999); });
    expectThrow([&] { f.catalog.softDeleteRoom(-1); });
    expectThrow<ApplicationError>([&] { f.catalog.softDeleteRoom(999); });
    assert(!f.films.isDirty() && !f.rooms.isDirty());
    f.catalog.eraseFilm(shortTitle);
    assert(!f.films.titleExistsExact("Up"));
    assert(f.catalog.addFilm("Up", 90) > shortTitle);
    currentTime = "2026-11-01 18:00";
    expectThrow<ApplicationError>([&] { f.sales.sell(screeningId, 3, true); });
}

void testDeletedScreeningParents() {
    Fixture f;
    const EntityId activeFilm = f.catalog.addFilm("Active", 90);
    const EntityId hiddenFilm = f.catalog.addFilm("Hidden", 90);
    const EntityId hiddenRoom = f.catalog.addRoom("Hidden room", 1, 1);
    const EntityId id = f.schedule.add(1, 1, "2026-11-01 18:00", 80000);
    f.catalog.softDeleteFilm(1);
    // The old screening still occupies its room even though its film is hidden.
    expectThrow<ApplicationError>([&] { f.schedule.add(activeFilm, 1, "2026-11-01 18:30", 80000); });
    f.catalog.softDeleteRoom(1);
    f.catalog.softDeleteFilm(hiddenFilm);
    f.catalog.softDeleteRoom(hiddenRoom);
    expectThrow<ApplicationError>([&] { f.schedule.add(1, 2, "2026-11-01 21:00", 80000); });
    expectThrow<ApplicationError>([&] { f.schedule.add(activeFilm, 1, "2026-11-01 21:00", 80000); });
    f.schedule.update(id, 1, 1, "2026-11-01 21:00", 90000);
    expectThrow<ApplicationError>([&] { f.schedule.update(id, hiddenFilm, 1, "2026-11-01 21:00", 90000); });
    expectThrow<ApplicationError>([&] { f.schedule.update(id, 1, hiddenRoom, "2026-11-01 21:00", 90000); });
    f.schedule.update(id, activeFilm, 1, "2026-11-01 21:00", 90000);
    f.schedule.update(id, activeFilm, 2, "2026-11-01 21:00", 90000);
    expectThrow<ApplicationError>([&] { f.schedule.update(id, 1, 2, "2026-11-01 21:00", 90000); });
    expectThrow<ApplicationError>([&] { f.schedule.update(id, activeFilm, 1, "2026-11-01 21:00", 90000); });
}

void testSoftDeleteAllocationRollback() {
    for (bool deletingRoom : {false, true}) {
        bool completed = false;
        for (int failAt = 0; failAt < 300; ++failAt) {
            Fixture f;
            const Film* film = f.films.findById(1);
            const Auditorium* room = f.rooms.findById(1);
            const Seat* seat = f.seats.findById(1);
            f.markSaved();
            allocationsBeforeFailure = failAt;
            try {
                if (deletingRoom) f.catalog.softDeleteRoom(1);
                else f.catalog.softDeleteFilm(1);
                completed = true;
            } catch (const std::bad_alloc&) {
            }
            allocationsBeforeFailure = -1;
            assert(f.films.findById(1) == film && f.rooms.findById(1) == room);
            assert(f.seats.findById(1) == seat && !f.seats.isDirty());
            assert(f.films.nextId() == 2 && f.rooms.nextId() == 3);
            assert(f.films.titleExistsExact("Film"));
            if (completed) {
                assert(deletingRoom ? room->isDeleted() : film->isDeleted());
                break;
            }
            assert(!film->isDeleted() && !room->isDeleted());
            assert(!f.films.isDirty() && !f.rooms.isDirty());
        }
        assert(completed);
    }
}

void testScheduling() { // FR-SHOW-*, SAT-02, SAT-03.
    Fixture f;
    const auto first = f.schedule.add(1, 1, "2026-11-01 23:00", 80000);
    assert(f.schedule.endTime(first) == "2026-11-02 01:00");
    f.markSaved();
    for (const char* start : {"2026-11-01 23:00", "2026-11-01 22:00",
                              "2026-11-01 20:46", "2026-11-02 01:14"}) {
        expectThrow<ApplicationError>([&] { f.schedule.add(1, 1, start, 80000); });
    }
    expectThrow<ApplicationError>([&] { f.schedule.add(1, 1, currentTime, 80000); });
    expectThrow<ApplicationError>([&] { f.schedule.add(1, 1, "2026-10-19 09:59", 80000); });
    expectThrow<ApplicationError>([&] { f.schedule.add(999, 1, "2026-11-02 18:00", 80000); });
    expectThrow<ApplicationError>([&] { f.schedule.add(1, 999, "2026-11-02 18:00", 80000); });
    expectThrow([&] { f.schedule.add(1, 1, "2026-11-31 18:00", 80000); });
    expectThrow([&] { f.schedule.add(1, 1, "2026-11-02 18:00", 0); });
    assert(!f.screenings.isDirty() && f.screenings.size() == 1 && f.screenings.nextId() == 2);
    const auto after = f.schedule.add(1, 1, "2026-11-02 01:15", 90000);
    f.schedule.add(1, 1, "2026-11-01 20:45", 80000);
    const auto otherRoom = f.schedule.add(1, 2, "2026-11-01 23:00", 80000);
    f.schedule.update(first, 1, 1, "2026-11-01 23:00", 85000);
    assert(f.schedule.find(first).ticketPrice() == 85000);
    f.markSaved();
    expectThrow<ApplicationError>([&] { f.schedule.update(after, 1, 1, "2026-11-02 01:14", 90000); });
    assert(!f.screenings.isDirty() && f.schedule.find(after).startTime() == "2026-11-02 01:15");
    f.schedule.erase(otherRoom);
    assert(!f.screenings.findById(otherRoom));
    LinkedList<Screening> screenings;
    f.schedule.list("2026-11-02", 1, 1, true, screenings);
    assert(screenings.size() == 1 && (*screenings.begin()).id() == after);
    currentTime = "2026-11-02 01:15";
    f.schedule.list("", 0, 0, true, screenings);
    assert(screenings.empty());
    f.schedule.list("", 0, 0, false, screenings);
    assert(screenings.size() == 3);
    expectThrow([&] { f.schedule.list("2026-02-30", 0, 0, false, screenings); });
    expectThrow([&] { f.schedule.list("", -1, 0, false, screenings); });
    assert(screenings.size() == 3);
    expectThrow<ApplicationError>([&] { f.schedule.erase(999); });
}

void testLookupValidation() {
    Fixture f;
    const EntityId show = f.schedule.add(1, 1, "2026-11-01 18:00", 80000);
    for (EntityId id : {EntityId(0), EntityId(-1)}) {
        expectThrow([&] { f.catalog.film(id); });
        expectThrow([&] { f.catalog.room(id); });
        expectThrow([&] { f.schedule.find(id); });
        expectThrow([&] { f.sales.find(id); });
        expectThrow([&] { f.sales.preview(id, 1); });
        expectThrow([&] { f.sales.preview(show, id); });
        expectThrow([&] { f.sales.seatMap(id); });
    }
    expectThrow<ApplicationError>([&] { f.catalog.film(999); });
    expectThrow<ApplicationError>([&] { f.catalog.room(999); });
    expectThrow<ApplicationError>([&] { f.schedule.find(999); });
    expectThrow<ApplicationError>([&] { f.sales.seatMap(999); });
    assert(&f.catalog.film(1) == f.films.findById(1));
    assert(&f.catalog.room(1) == f.rooms.findById(1));
    assert(&f.schedule.find(show) == f.screenings.findById(show));
    assert(&f.schedule.find(show).film() == f.films.findById(1));
    assert(&f.schedule.find(show).auditorium() == f.rooms.findById(1));
    expectThrow<ApplicationError>([&] { f.catalog.eraseFilm(1); });
    expectThrow<ApplicationError>([&] { f.catalog.eraseRoom(1); });
    assert(f.tickets.empty());
}

void testQueryResultOwnership() {
    Fixture f;
    f.markSaved();
    LinkedList<Film> films;
    f.catalog.films("", films);
    assert(&*films.begin() != f.films.findById(1));
    f.catalog.updateFilm(1, "Renamed", 120);
    assert((*films.begin()).title() == "Film");
    films.clear();
    assert(f.films.size() == 1);
    films.pushBack(Film(99, "Keep on failure", 90));
    f.markSaved();

    allocationsBeforeFailure = 0;
    bool failed = false;
    try {
        f.catalog.films("", films);
    } catch (const std::bad_alloc&) {
        failed = true;
    }
    allocationsBeforeFailure = -1;
    assert(failed && films.size() == 1 && (*films.begin()).id() == 99);
    assert(!f.films.isDirty());
    f.catalog.films("", films);
    assert(films.size() == 1 && (*films.begin()).title() == "Renamed");
    assert(!f.films.isDirty());
}

void testTicketResultReferences() {
    Fixture f;
    const EntityId show = f.schedule.add(1, 1, "2026-11-01 18:00", 80000);
    const SaleDetails preview = f.sales.preview(show, 1);
    assert(&preview.film == f.films.findById(1));
    assert(&preview.room == f.rooms.findById(1));
    assert(&preview.screening == f.screenings.findById(show));
    assert(&preview.seat == f.seats.findById(1));
    assert(&preview.screening.film() == &preview.film);
    assert(&preview.screening.auditorium() == &preview.room);
    assert(&preview.seat.auditorium() == &preview.room);

    const SaleDetails copied = preview;
    f.catalog.updateFilm(1, "Renamed", 120);
    assert(preview.film.title() == "Renamed" && preview.screening.film().title() == "Renamed");
    assert(&copied.film == &preview.film && &copied.screening == &preview.screening);

    f.schedule.update(show, 1, 1, "2026-11-01 19:00", 90000);
    const SaleDetails refreshed = f.sales.preview(show, 1);
    assert(refreshed.endTime == "2026-11-01 21:00");
    assert(&refreshed.screening == f.screenings.findById(show));

    const EntityId ticketId = f.sales.sell(show, 1, true);
    const TicketDetails found = f.sales.find(ticketId);
    assert(&found.ticket == f.tickets.findById(ticketId));
    assert(&found.ticket.screening() == &found.sale.screening);
    assert(&found.ticket.seat() == &found.sale.seat);

    LinkedList<TicketDetails> daily;
    f.sales.listBySaleDate("2026-10-19", daily);
    assert(daily.size() == 1);
    const TicketDetails& listed = *daily.begin();
    assert(&listed.ticket == &found.ticket && &listed.sale.film == &found.sale.film);
    f.catalog.softDeleteFilm(1);
    assert(found.sale.film.isDeleted() && listed.sale.screening.film().isDeleted());
    daily.clear();
    assert(f.tickets.findById(ticketId) == &found.ticket);
}

void testDateTimeHelper() {
    const date_time::Clock clock = fakeClock;
    assert(clock() == currentTime);
    const std::int64_t maximum = date_time::toMinutes("9999-12-31 23:59");
    assert(date_time::toMinutes("0001-01-01 00:00") == 0);
    const char* dates[] = {"0001-01-01 00:00", "1900-03-01 00:00",
                           "2000-02-29 23:59", "2026-12-31 23:59", "9999-12-31 23:59"};
    for (const char* date : dates) {
        assert(date_time::fromMinutes(date_time::toMinutes(date)) == date);
    }
    const std::int64_t leapDay = date_time::toMinutes("2000-02-28 23:59");
    assert(date_time::fromMinutes(date_time::addMinutes(leapDay, 1)) == "2000-02-29 00:00");
    assert(date_time::fromMinutes(date_time::addMinutes(leapDay, -1)) == "2000-02-28 23:58");
    const std::int64_t nonLeapDay = date_time::toMinutes("1900-02-28 23:59");
    assert(date_time::fromMinutes(date_time::addMinutes(nonLeapDay, 1)) == "1900-03-01 00:00");
    assert(date_time::addMinutes(0, maximum) == maximum);
    assert(date_time::addMinutes(maximum, -maximum) == 0);
    date_time::validateDate("2000-02-29");
    expectThrow([] { date_time::toMinutes("bad time"); });
    expectThrow([] { date_time::toMinutes("2026-01-01 24:00"); });
    expectThrow([] { date_time::validateDate("1900-02-29"); });
    expectThrow([] { date_time::validateDate("2026-01-01 00:00"); });
    expectThrow<std::out_of_range>([] { date_time::fromMinutes(-1); });
    expectThrow<std::out_of_range>([&] { date_time::fromMinutes(maximum + 1); });
    expectThrow<std::out_of_range>([] { date_time::addMinutes(-1, 1); });
    expectThrow<std::out_of_range>([&] { date_time::addMinutes(maximum + 1, -1); });
    expectThrow<std::overflow_error>([] { date_time::addMinutes(0, -1); });
    expectThrow<std::overflow_error>([&] { date_time::addMinutes(maximum, 1); });
    expectThrow<std::overflow_error>([] {
        date_time::addMinutes(1, std::numeric_limits<std::int64_t>::min());
    });
    expectThrow<std::overflow_error>([] {
        date_time::addMinutes(1, std::numeric_limits<std::int64_t>::max());
    });
}

void testCalendarAndOverflow() {
    Fixture f;
    currentTime = "0001-01-01 00:00";
    const char* starts[] = {"0001-01-01 00:01", "1900-02-28 23:00", "2000-02-28 23:00",
                            "2000-02-29 23:00", "2026-12-31 23:00", "9999-12-31 21:44"};
    const char* ends[] = {"0001-01-01 02:01", "1900-03-01 01:00", "2000-02-29 01:00",
                          "2000-03-01 01:00", "2027-01-01 01:00", "9999-12-31 23:44"};
    for (std::size_t i = 0; i < 6; ++i) {
        const auto id = f.schedule.add(1, 1, starts[i], 1);
        assert(f.schedule.endTime(id) == ends[i]);
    }
    expectThrow<std::overflow_error>([&] { f.schedule.add(1, 2, "9999-12-31 21:45", 1); });
    const auto huge = f.catalog.addFilm("Huge", std::numeric_limits<std::int64_t>::max());
    expectThrow<std::overflow_error>([&] { f.schedule.add(huge, 2, "2027-01-01 00:00", 1); });
    f.seats.insert(Seat(std::numeric_limits<EntityId>::max(), f.catalog.room(2), 1, 3));
    const auto size = f.seats.size();
    expectThrow<std::overflow_error>([&] { f.catalog.updateRoom(2, "No ID space", 1, 1); });
    assert(f.seats.size() == size && f.catalog.room(2).capacity() == 2);
    f.catalog.eraseRoom(2);
    expectThrow<std::overflow_error>([&] { f.seats.nextId(); });
    expectThrow([&] {
        ScreeningService invalid(f.films, f.rooms, f.screenings, f.tickets, nullptr);
    });
    expectThrow([&] {
        TicketService invalid(f.seats, f.screenings, f.tickets, nullptr);
    });
    assert(date_time::validateDateTime(date_time::localMinuteNow()).size() == 16);
}

void testSales() { // SAT-04/05/06/07/10/11/13, FR-SALE-*, FR-QUERY-*, FR-REPORT-*.
    Fixture f;
    const auto first = f.schedule.add(1, 1, "2026-11-01 18:00", 80000);
    const auto second = f.schedule.add(1, 1, "2026-11-01 20:15", 90000);
    f.markSaved();
    const auto preview = f.sales.preview(first, 1);
    assert(preview.film.title() == "Film" && preview.room.id() == 1);
    assert(preview.endTime == "2026-11-01 20:00" && preview.screening.ticketPrice() == 80000);
    expectThrow<ApplicationError>([&] { f.sales.sell(first, 1, false); });
    assert(f.tickets.empty() && !f.tickets.isDirty() && !f.sales.seatMap(first)->at(0, 0).sold);
    expectThrow<ApplicationError>([&] { f.sales.sell(first, 13, true); });
    expectThrow<ApplicationError>([&] { f.sales.sell(first, 999, true); });
    expectThrow<ApplicationError>([&] { f.sales.sell(999, 1, true); });
    assert(f.tickets.empty());
    const auto ticket = f.sales.sell(first, 1, true);
    assert(ticket == 1 && f.tickets.isDirty());
    assert(f.sales.seatMap(first)->at(0, 0).sold && !f.sales.seatMap(second)->at(0, 0).sold);
    f.markSaved();
    expectThrow<ApplicationError>([&] { f.sales.sell(first, 1, true); });
    assert(f.tickets.size() == 1 && !f.tickets.isDirty() && f.tickets.nextId() == 2);
    assert(f.sales.sell(second, 1, true) == 2);
    auto report = f.sales.revenue("2026-10-19");
    assert(report.ticketCount == 2 && report.amount == 170000);
    int listed = 0;
    LinkedList<TicketDetails> tickets;
    f.sales.listBySaleDate("2026-10-19", tickets);
    for (const TicketDetails& details : tickets) {
        assert(details.ticket.id() == listed + 1);
        assert(details.sale.film.title() == "Film" && details.sale.room.name() == "Room");
        ++listed;
    }
    assert(listed == 2);
    report = f.sales.revenue("2026-11-01");
    assert(report.ticketCount == 0 && report.amount == 0);
    f.sales.listBySaleDate("2026-11-01", tickets);
    assert(tickets.empty());
    const auto found = f.sales.find(ticket);
    assert(found.ticket.unitPrice() == 80000 && found.ticket.soldAt() == "2026-10-19 10:00");
    assert(found.sale.seat.rowNumber() == 1 && found.sale.seat.seatNumber() == 1);
    expectThrow([&] { f.sales.find(0); });
    expectThrow<ApplicationError>([&] { f.sales.find(999); });
    expectThrow([&] { f.sales.revenue("2026-02-30"); });
    expectThrow([&] { f.sales.listBySaleDate("2026-02-30", tickets); });
    f.markSaved();
    expectThrow<ApplicationError>([&] { f.schedule.erase(first); });
    expectThrow<ApplicationError>([&] { f.schedule.update(first, 1, 1, "2026-11-02 18:00", 1); });
    assert(!f.screenings.isDirty());
    f.catalog.updateFilm(1, "Current title", 120);
    assert(f.sales.find(ticket).sale.film.title() == "Current title");

    currentTime = "2026-11-01 17:59";
    f.sales.preview(first, 2);
    currentTime = "2026-11-01 18:00";
    expectThrow<ApplicationError>([&] { f.sales.sell(first, 2, true); });
    currentTime = "2026-11-01 18:01";
    expectThrow<ApplicationError>([&] { f.sales.sell(first, 2, true); });
    assert(f.tickets.size() == 2 && !f.tickets.isDirty());
    assert(f.sales.find(ticket).ticket.id() == ticket);
    currentTime = "bad clock";
    expectThrow([&] { f.sales.sell(second, 2, true); });

    // Report uses ticket snapshots, not the current screening price.
    f.screenings.update(first, Screening(first, f.catalog.film(1), f.catalog.room(1),
                                         "2026-11-01 18:00", 1));
    assert(f.sales.revenue("2026-10-19").amount == 170000);
    f.tickets.insert(Ticket(3, f.schedule.find(first), *f.seats.findById(2),
                            "2026-10-19 11:00", std::numeric_limits<std::int64_t>::max()));
    expectThrow<std::overflow_error>([&] { f.sales.revenue("2026-10-19"); });
}

void testAllocationRollback() { // FR-ROOM-07/08, FR-SALE-09, NFR-03/11.
    for (int operation = 0; operation < 6; ++operation) {
        for (bool initiallyDirty : {false, true}) {
            bool succeeded = false;
            for (int budget = 0; budget < 500; ++budget) {
                Fixture f;
                f.schedule.add(1, 1, "2026-11-01 18:00", 80000);
                for (EntityId seat = 1; seat <= 8; ++seat) {
                    f.sales.sell(1, seat, true);
                }
                const auto spare = f.schedule.add(1, 1, "2026-11-02 18:00", 80000);
                if (!initiallyDirty) {
                    f.markSaved();
                }
                const Seat* originalSeat = f.seats.findById(13);
                allocationsBeforeFailure = budget;
                bool failed = false;
                try {
                    switch (operation) {
                    case 0: f.catalog.addRoom("New room with a title requiring allocation", 2, 5); break;
                    case 1: f.catalog.updateRoom(2, "New room title requiring allocation", 2, 5); break;
                    case 2: f.catalog.eraseRoom(2); break;
                    case 3: f.sales.sell(1, 9, true); break;
                    case 4: f.catalog.updateFilm(1, "New film title requiring allocation", 120); break;
                    case 5: f.schedule.update(spare, 1, 1, "2026-11-03 18:00", 90000); break;
                    }
                } catch (const std::bad_alloc&) {
                    failed = true;
                }
                allocationsBeforeFailure = -1;
                if (failed) {
                    assert(f.rooms.size() == 2 && f.rooms.nextId() == 3);
                    assert(f.catalog.room(2).name() == "Other room" && f.catalog.room(2).capacity() == 2);
                    assert(f.seats.size() == 14 && f.seats.nextId() == 15);
                    assert(f.seats.findById(13) == originalSeat);
                    assert(f.tickets.size() == 8 && f.tickets.nextId() == 9);
                    assert(!f.sales.seatMap(1)->at(2, 0).sold);
                    assert(f.sales.revenue("2026-10-19").amount == 640000);
                    assert(f.catalog.film(1).title() == "Film");
                    assert(f.schedule.find(spare).startTime() == "2026-11-02 18:00");
                    assert(f.rooms.isDirty() == initiallyDirty && f.seats.isDirty() == initiallyDirty);
                    assert(f.tickets.isDirty() == initiallyDirty && f.films.isDirty() == initiallyDirty);
                    assert(f.screenings.isDirty() == initiallyDirty);
                } else {
                    succeeded = true;
                    if (operation <= 2) {
                        assert(f.rooms.isDirty() && f.seats.isDirty());
                        assert(f.tickets.isDirty() == initiallyDirty);
                        assert(f.seats.size() == (operation == 0 ? 24u : operation == 1 ? 22u : 12u));
                        if (operation != 2) {
                            assert(f.catalog.seatMap(operation == 0 ? 3 : 2)->size() == 10);
                        }
                    } else if (operation == 3) {
                        assert(f.tickets.size() == 9 && f.sales.seatMap(1)->at(2, 0).sold);
                    } else if (operation == 4) {
                        assert(f.catalog.film(1).title() == "New film title requiring allocation");
                    } else {
                        assert(f.schedule.find(spare).ticketPrice() == 90000);
                    }
                }
                for (const Seat& seat : f.seats) {
                    assert(f.seats.findById(seat.id()) == &seat);
                    assert(f.rooms.findById(seat.auditoriumId()) == &seat.auditorium());
                }
                for (const Ticket& ticket : f.tickets) {
                    assert(f.screenings.findById(ticket.screeningId()) == &ticket.screening());
                    assert(f.seats.findById(ticket.seatId()) == &ticket.seat());
                }
                if (succeeded) {
                    break;
                }
            }
            assert(succeeded);
        }
    }
}

void testSeatMapHelper() {
    const Auditorium room(1, "Room", 2, 2);
    const Seat seat(1, room, 2, 1);
    LinkedList<const Seat*> seats;
    seats.pushBack(&seat);
    // The helper permits holes; a complete room is a service rule.
    const auto map = makeSeatMap(2, 2, seats);
    assert(map->at(1, 0).seatId == 1 && !map->at(1, 0).sold);
    assert(map->at(0, 0).seatId == 0 && !map->at(0, 0).sold);
    assert(&seatMapCell(*map, seat) == &map->at(1, 0));
    expectThrow([&] { makeSeatMap(0, 2, seats); });
    expectThrow([&] { makeSeatMap(-1, 2, seats); });
    expectThrow([&] { makeSeatMap(1, 2, seats); });
    expectThrow<std::length_error>([&] {
        makeSeatMap(std::numeric_limits<std::int64_t>::max(), 2, seats);
    });
    seats.pushBack(&seat);
    expectThrow([&] { makeSeatMap(2, 2, seats); });
    LinkedList<const Seat*> invalid;
    invalid.pushBack(nullptr);
    expectThrow([&] { makeSeatMap(2, 2, invalid); });
}

void testInvalidMapsAndReconfirmation() {
    Fixture f;
    const auto show = f.schedule.add(1, 1, "2026-11-01 18:00", 80000);
    assert(f.sales.preview(show, 1).screening.ticketPrice() == 80000);
    assert(f.sales.preview(show, 1).screening.ticketPrice() == 80000);
    f.schedule.update(show, 1, 1, "2026-11-01 18:00", 90000);
    const auto ticket = f.sales.sell(show, 1, true);
    assert(f.sales.find(ticket).ticket.unitPrice() == 90000);
    expectThrow<ApplicationError>([&] { f.sales.sell(show, 1, true); });

    f.seats.erase(2);
    expectThrow([&] { f.catalog.seatMap(1); });
    expectThrow([&] { f.sales.seatMap(show); });
    f.seats.insert(Seat(2, f.catalog.room(1), 1, 2));
    f.seats.erase(3);
    f.seats.insert(Seat(3, f.catalog.room(1), 1, 2));
    // A full count is insufficient if two records occupy the same cell.
    expectThrow([&] { f.catalog.seatMap(1); });
    expectThrow([&] { f.sales.seatMap(show); });
    f.seats.update(3, Seat(3, f.catalog.room(1), 1, 3));
    f.seats.insert(Seat(15, f.catalog.room(1), 1, 2));
    expectThrow([&] { f.sales.seatMap(show); });
    f.seats.erase(15);
    f.seats.insert(Seat(16, f.catalog.room(1), 4, 1));
    expectThrow([&] { f.sales.seatMap(show); });
    expectThrow<ApplicationError>([&] { f.sales.sell(show, 16, true); });
    f.seats.erase(16);
    assert(!f.tickets.insert(Ticket(2, f.schedule.find(show), *f.seats.findById(1),
                                   "2026-10-19 10:00", 90000)));
    assert(f.sales.seatMap(show)->at(0, 0).sold);

    Fixture other;
    other.schedule.add(1, 1, "2026-11-01 18:00", 80000);
    expectThrow([&] {
        Ticket invalid(1, other.schedule.find(1), *other.seats.findById(13),
                       "2026-10-19 10:00", 80000);
    });
}

void testPerformanceBaseline() { // NFR-02.
    FilmRepository films;
    AuditoriumRepository rooms;
    SeatRepository seats;
    ScreeningRepository screenings;
    TicketRepository tickets;
    RoomStorage roomStorage(rooms, seats, tickets);
    CatalogService catalog(films, rooms, seats, screenings, roomStorage);
    for (int index = 1; index <= 100; ++index) {
        catalog.addFilm("Film " + std::to_string(index), 90);
    }
    for (int index = 1; index <= 10; ++index) {
        catalog.addRoom("Room " + std::to_string(index), 10, 20);
    }
    EntityId ticketId = 1;
    for (int index = 0; index < 1000; ++index) {
        const EntityId screeningId = index + 1;
        const EntityId filmId = index % 100 + 1;
        const EntityId roomId = index % 10 + 1;
        const int dayIndex = index / 10;
        std::ostringstream start;
        start << "2099-" << std::setfill('0') << std::setw(2) << dayIndex / 28 + 1
              << '-' << std::setw(2) << dayIndex % 28 + 1 << " 18:00";
        assert(screenings.insert(Screening(screeningId, *films.findById(filmId),
                                           *rooms.findById(roomId), start.str(), 80000)));
        const Screening& screening = *screenings.findById(screeningId);
        const EntityId firstSeat = (roomId - 1) * 200 + 1;
        for (int seat = 0; seat < 10; ++seat) {
            assert(tickets.insert(Ticket(ticketId++, screening, *seats.findById(firstSeat + seat),
                                         "2026-10-19 10:00", 80000)));
        }
    }
    ScreeningService schedule(films, rooms, screenings, tickets, fakeClock);
    TicketService sales(seats, screenings, tickets, fakeClock);
    const auto check = [](auto operation) {
        const auto start = std::chrono::steady_clock::now();
        operation();
        assert(std::chrono::steady_clock::now() - start < std::chrono::seconds(2));
    };
    check([&] {
        LinkedList<Screening> matches;
        schedule.list("2099-01-01", 0, 0, false, matches);
        assert(matches.size() == 10);
    });
    check([&] { assert(sales.find(10000).ticket.id() == 10000); });
    check([&] {
        auto map = sales.seatMap(1);
        assert(map->size() == 200 && map->at(0, 0).sold && !map->at(0, 10).sold);
    });
    check([&] {
        const auto revenue = sales.revenue("2026-10-19");
        assert(revenue.ticketCount == 10000 && revenue.amount == 800000000);
    });
}

int main() {
    testCatalog();
    testCatalogNameUniqueness();
    testDeletionPolicy();
    testSoftDeletion();
    testDeletedScreeningParents();
    testSoftDeleteAllocationRollback();
    testScheduling();
    testLookupValidation();
    testQueryResultOwnership();
    testTicketResultReferences();
    testDateTimeHelper();
    testCalendarAndOverflow();
    testSales();
    testAllocationRollback();
    testSeatMapHelper();
    testInvalidMapsAndReconfirmation();
    testPerformanceBaseline();
    std::cout << "Service checks passed\n";
}
