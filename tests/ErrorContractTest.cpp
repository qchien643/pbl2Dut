#ifdef NDEBUG
#undef NDEBUG
#endif

#include "shared/errors/ApplicationError.h"
#include "repositories/AuditoriumRepository.h"
#include "repositories/FilmRepository.h"
#include "repositories/SeatRepository.h"
#include "repositories/ScreeningRepository.h"
#include "repositories/RoomStorage.h"
#include "services/CatalogService.h"
#include "services/ScreeningService.h"
#include "services/TicketService.h"

#include <cassert>
#include <iostream>

const char* now = "2026-10-19 10:00";
std::string clockNow() { return now; }

struct Fixture
{
    FilmRepository films;
    AuditoriumRepository rooms;
    SeatRepository seats;
    ScreeningRepository screenings;
    TicketRepository tickets;
    RoomStorage storage{rooms, seats, tickets};
    CatalogService catalog{films, rooms, seats, screenings, storage};
    ScreeningService schedule{films, rooms, screenings, tickets, clockNow};
    TicketService sales{seats, screenings, tickets, clockNow};

    void markSaved()
    {
        films.markSaved();
        rooms.markSaved();
        seats.markSaved();
        screenings.markSaved();
        tickets.markSaved();
    }
};

template <typename Function>
void expectCode(Function action, ErrorCode code)
{
    bool caught = false;
    try { action(); }
    catch (const ApplicationError& error)
    {
        assert(error.code() == code && error.what()[0] != '\0');
        caught = true;
    }
    assert(caught);
}

void testBusinessCodes()
{
    Fixture f;
    expectCode([&] { f.catalog.film(1); }, ErrorCode::NotFound);
    expectCode([&] { f.catalog.room(1); }, ErrorCode::NotFound);
    expectCode([&] { f.schedule.find(1); }, ErrorCode::NotFound);
    expectCode([&] { f.sales.find(1); }, ErrorCode::NotFound);
    expectCode([&] { f.catalog.addFilm("  ", 90); }, ErrorCode::EmptyName);
    expectCode([&] { f.catalog.addRoom("Bad|name", 1, 1); }, ErrorCode::InvalidName);
    assert(f.films.empty() && f.rooms.empty() && f.films.nextId() == 1);

    assert(f.catalog.addFilm("Film", 90) == 1);
    assert(f.catalog.addRoom("Room", 1, 2) == 1);
    assert(f.catalog.addRoom("Other", 1, 1) == 2);
    assert(f.schedule.add(1, 1, "2026-11-01 18:00", 80000) == 1);
    f.markSaved();
    expectCode([&] { f.catalog.addFilm("Film", 90); }, ErrorCode::FilmTitleExists);
    expectCode([&] { f.catalog.addRoom("Room", 1, 2); }, ErrorCode::RoomNameExists);
    expectCode([&] { f.catalog.updateFilm(1, "Film", 100); }, ErrorCode::FilmDurationLocked);
    expectCode([&] { f.catalog.eraseFilm(1); }, ErrorCode::FilmReferenced);
    expectCode([&] { f.catalog.eraseRoom(1); }, ErrorCode::RoomReferenced);
    expectCode([&] { f.schedule.add(1, 1, "2026-11-01 19:44", 1); }, ErrorCode::ScreeningOverlap);
    expectCode([&] { f.schedule.add(1, 1, now, 1); }, ErrorCode::ScreeningNotFuture);
    expectCode([&] { f.sales.sell(1, 1, false); }, ErrorCode::CashConfirmationRequired);
    expectCode([&] { f.sales.sell(1, 3, true); }, ErrorCode::InvalidScreeningSeat);
    assert(!f.films.isDirty() && !f.rooms.isDirty() && !f.seats.isDirty());
    assert(!f.screenings.isDirty() && !f.tickets.isDirty());
    assert(f.films.nextId() == 2 && f.rooms.nextId() == 3);
    assert(f.screenings.nextId() == 2 && f.tickets.nextId() == 1);

    LinkedList<Film> output;
    f.catalog.films("film", output);
    expectCode([&] { f.catalog.films("fi", output); }, ErrorCode::SearchWordTooShort);
    assert(output.size() == 1 && (*output.begin()).id() == 1);
    assert(f.sales.sell(1, 1, true) == 1);
    f.markSaved();
    expectCode([&] { f.sales.sell(1, 1, true); }, ErrorCode::SeatAlreadySold);
    expectCode([&] { f.sales.preview(1, 1); }, ErrorCode::SeatAlreadySold);
    expectCode([&] { f.schedule.erase(1); }, ErrorCode::ScreeningHasTickets);
    expectCode([&] { f.schedule.update(1, 1, 1, "2026-11-02 18:00", 1); }, ErrorCode::ScreeningHasTickets);
    assert(!f.screenings.isDirty() && !f.tickets.isDirty() && f.tickets.nextId() == 2);

    assert(f.catalog.addFilm("Hidden", 90) == 2);
    f.catalog.softDeleteFilm(2);
    expectCode([&] { f.schedule.add(2, 2, "2026-11-01 18:00", 1); }, ErrorCode::DeletedScreeningParent);
    now = "2026-11-01 18:00";
    expectCode([&] { f.sales.sell(1, 2, true); }, ErrorCode::ScreeningStarted);
    assert(f.sales.find(1).ticket.unitPrice() == 80000);

    // Validation without a dedicated code stays a standard exception.
    bool invalidId = false;
    try { f.catalog.film(-1); }
    catch (const std::invalid_argument&) { invalidId = true; }
    assert(invalidId);
}

class RejectingFilms : public Repository<Film, IFilmRepository>
{
public:
    bool insert(const Film&) override { return false; }
    bool titleExistsExact(const std::string&, EntityId) const override { return false; }
    void searchTitle(const std::string&, LinkedList<const Film*>& result) const override { result.clear(); }
};

class RejectingRooms : public Repository<Auditorium>
{
public:
    bool insert(const Auditorium&) override { return false; }
};

void testWriteFailureCodes()
{
    Fixture f;
    RejectingFilms films;
    RejectingRooms rooms;
    RoomStorage storage(rooms, f.seats, f.tickets);
    CatalogService catalog(films, rooms, f.seats, f.screenings, storage);
    expectCode([&] { catalog.addFilm("Rejected", 90); }, ErrorCode::WriteFailed);
    expectCode([&] { catalog.addRoom("Rejected", 1, 1); }, ErrorCode::WriteFailed);
    assert(films.empty() && rooms.empty() && f.seats.empty());
    assert(!films.isDirty() && !rooms.isDirty() && !f.seats.isDirty());
    assert(films.nextId() == 1 && rooms.nextId() == 1 && f.seats.nextId() == 1);
}

int main()
{
    testBusinessCodes();
    testWriteFailureCodes();
    std::cout << "Error contract checks passed\n";
}
