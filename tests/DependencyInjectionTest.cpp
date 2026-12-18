#ifdef NDEBUG
#undef NDEBUG
#endif

#include "services/CatalogService.h"
#include "shared/errors/ApplicationError.h"
#include "services/ScreeningService.h"
#include "services/TicketService.h"
#include "shared/helpers/TextNormalization.h"
#include "repositories/FilmRepository.h"
#include "repositories/ScreeningRepository.h"
#include "repositories/Repository.h"

#include <cassert>
#include <limits>
#include <list>
#include <stdexcept>
#include <type_traits>

// Independent implementation: no Repository<T>, hash table or storage iterator.
template <typename T, typename Contract = IRepository<T>>
class TestRepository : public Contract
{
public:
    bool rejectWrites = false;
    std::size_t size() const noexcept override { return records_.size(); }
    bool isDirty() const noexcept override { return dirty_; }
    void markSaved() noexcept override { dirty_ = false; }
    EntityId highestId() const noexcept override { return highestId_; }
    void markReplaced(EntityId previous) noexcept override
    {
        if (highestId_ < previous) highestId_ = previous;
        dirty_ = true;
    }
    EntityId nextId() const override
    {
        if (highestId_ == std::numeric_limits<EntityId>::max())
            throw std::overflow_error("IDs exhausted");
        return highestId_ + 1;
    }

    const T* findById(EntityId id) const noexcept override
    {
        for (const T& value : records_)
            if (value.id() == id) return &value;
        return nullptr;
    }

    bool insert(const T& value) override
    {
        if (rejectWrites || findById(value.id())) return false;
        if (value.id() <= 0) throw std::invalid_argument("Invalid ID");
        records_.push_back(value);
        if (value.id() > highestId_) highestId_ = value.id();
        dirty_ = true;
        return true;
    }

    bool update(EntityId id, const T& value) override
    {
        if (id != value.id()) throw std::invalid_argument("ID mismatch");
        if (rejectWrites) return false;
        for (T& current : records_)
        {
            if (current.id() == id)
            {
                T replacement(value);
                using std::swap;
                swap(current, replacement);
                dirty_ = true;
                return true;
            }
        }
        return false;
    }

    bool erase(EntityId id) noexcept override
    {
        for (auto it = records_.begin(); it != records_.end(); ++it)
        {
            if (it->id() == id)
            {
                records_.erase(it);
                dirty_ = true;
                return true;
            }
        }
        return false;
    }

    void list(LinkedList<const T*>& result) const override
    {
        LinkedList<const T*> snapshot;
        for (const T& value : records_) snapshot.pushBack(&value);
        result.swap(snapshot);
    }

private:
    std::list<T> records_;
    EntityId highestId_ = 0;
    bool dirty_ = false;
};

class TestFilmRepository : public TestRepository<Film, IFilmRepository>
{
public:
    bool titleExistsExact(const std::string& title, EntityId excludedId = 0) const override
    {
        LinkedList<const Film*> records;
        list(records);
        for (const Film* film : records)
            if (film->id() != excludedId && film->title() == title) return true;
        return false;
    }

    void searchTitle(const std::string& text, LinkedList<const Film*>& result) const override
    {
        // ponytail: DI-only substring fake; full search behavior is checked in FilmSearchTest.
        const auto query = text_normalization::normalize(text);
        LinkedList<const Film*> records;
        list(records);
        LinkedList<const Film*> matches;
        for (const Film* film : records)
            if (film->normalizedTitle().find(query) != std::u32string::npos) matches.pushBack(film);
        result.swap(matches);
    }
};

class TestScreeningRepository : public TestRepository<Screening, IScreeningRepository>
{
public:
    void filter(const std::string& date, EntityId filmId, EntityId roomId,
                LinkedList<const Screening*>& result) const override
    {
        if (!date.empty()) date_time::validateDate(date);
        if (filmId < 0 || roomId < 0) throw std::invalid_argument("Negative filter ID");
        LinkedList<const Screening*> records, matches;
        list(records);
        for (const Screening* record : records)
            if ((date.empty() || record->startTime().compare(0, 10, date) == 0)
                && (filmId == 0 || record->filmId() == filmId)
                && (roomId == 0 || record->auditoriumId() == roomId)) matches.pushBack(record);
        result.swap(matches);
    }
};

class TestSeatRepository : public TestRepository<Seat, ISeatRepository>
{
public:
    void list(LinkedList<const Seat*>&) const override
    {
        assert(false && "Seat maps must query by room, not list the entire store");
    }

    void listByRoom(EntityId roomId, LinkedList<const Seat*>& result) const override
    {
        field_validation::requirePositiveNumber(roomId, "Room ID");
        LinkedList<const Seat*> records, found;
        TestRepository<Seat, ISeatRepository>::list(records);
        for (const Seat* seat : records)
        {
            if (seat->auditoriumId() == roomId) found.pushBack(seat);
        }
        result.swap(found);
    }
};

class TestTicketRepository : public TestRepository<Ticket, ITicketRepository>
{
public:
    bool isSeatSold(EntityId screeningId, EntityId seatId) const override
    {
        field_validation::requirePositiveNumber(screeningId, "Screening ID");
        field_validation::requirePositiveNumber(seatId, "Seat ID");
        LinkedList<const Ticket*> records;
        listByScreening(screeningId, records);
        for (const Ticket* ticket : records)
            if (ticket->seatId() == seatId) return true;
        return false;
    }

    void listByScreening(EntityId screeningId, LinkedList<const Ticket*>& result) const override
    {
        field_validation::requirePositiveNumber(screeningId, "Screening ID");
        LinkedList<const Ticket*> records, found;
        list(records);
        for (const Ticket* ticket : records)
            if (ticket->screeningId() == screeningId) found.pushBack(ticket);
        result.swap(found);
    }

    bool insert(const Ticket& value) override
    {
        if (isSeatSold(value.screeningId(), value.seatId())) return false;
        return TestRepository<Ticket, ITicketRepository>::insert(value);
    }

    bool update(EntityId id, const Ticket& value) override
    {
        if (id != value.id()) throw std::invalid_argument("ID mismatch");
        if (findById(id) == nullptr) return false;
        LinkedList<const Ticket*> records;
        listByScreening(value.screeningId(), records);
        for (const Ticket* ticket : records)
            if (ticket->id() != id && ticket->seatId() == value.seatId()) return false;
        return TestRepository<Ticket, ITicketRepository>::update(id, value);
    }
};

// This test seeds rooms directly; fail explicitly if a room write is requested.
class UnusedRoomStorage : public IRoomStorage
{
public:
    void add(const Auditorium&, const LinkedList<Seat>&) override
    { throw std::logic_error("Unexpected room write"); }
    void update(const Auditorium&, const LinkedList<Seat>&) override
    { throw std::logic_error("Unexpected room write"); }
};

std::string testClock() { return "2026-11-18 09:00"; }

void testIndexedReplacement()
{
    {
        FilmRepository films;
        const auto maximum = std::numeric_limits<EntityId>::max();
        films.insert(Film(maximum, "Old", 90));
        const Film* old = films.findById(maximum);
        films.markSaved();
        FilmRepository staged;
        staged.insert(Film(1, "New", 90));
        const Film* prepared = staged.findById(1);
        films.replaceWith(staged);
        assert(films.findById(1) == prepared && staged.findById(maximum) == old);
        assert(films.highestId() == maximum && films.isDirty() && !staged.isDirty());
        bool exhausted = false;
        try { films.nextId(); } catch (const std::overflow_error&) { exhausted = true; }
        assert(exhausted && films.titleExistsExact("New") && !films.titleExistsExact("Old"));
        assert(staged.titleExistsExact("Old") && !staged.titleExistsExact("New"));
        films.markSaved();
        films.replaceWith(films);
        assert(!films.isDirty());
    }

    const Film film(1, "Film", 90);
    const Auditorium room(1, "Room", 1, 1);
    ScreeningRepository screenings;
    screenings.insert(Screening(100, film, room, "2026-11-18 10:00", 50000));
    screenings.erase(100);
    screenings.markSaved();
    {
        ScreeningRepository staged;
        staged.insert(Screening(1, film, room, "2026-11-19 10:00", 50000));
        const Screening* prepared = staged.findById(1);
        screenings.replaceWith(staged);
        assert(screenings.findById(1) == prepared && screenings.nextId() == 101);
        assert(screenings.isDirty() && !staged.isDirty());
        LinkedList<const Screening*> found;
        screenings.filter("2026-11-19", 1, 1, found);
        assert(found.size() == 1 && *found.begin() == prepared);
        staged.filter("2026-11-19", 1, 1, found);
        assert(found.empty());
    }
    assert(screenings.findById(1) && screenings.erase(1) && screenings.empty());
}

int main()
{
    static_assert(!std::is_base_of_v<Repository<Film>, FilmRepository>);
    static_assert(!std::is_base_of_v<Repository<Screening>, ScreeningRepository>);
    testIndexedReplacement();
    TestFilmRepository films;
    TestRepository<Auditorium> rooms;
    TestSeatRepository seats;
    TestScreeningRepository screenings;
    TestTicketRepository tickets;
    UnusedRoomStorage roomStorage;
    CatalogService catalog(films, rooms, seats, screenings, roomStorage);
    ScreeningService schedule(films, rooms, screenings, tickets, testClock);
    TicketService sales(seats, screenings, tickets, testClock);

    const EntityId filmId = catalog.addFilm("DIP", 90);
    bool duplicate = false;
    try { catalog.addFilm(" DIP ", 90); }
    catch (const ApplicationError& error) { assert(error.code() == ErrorCode::FilmTitleExists); duplicate = true; }
    assert(duplicate && films.nextId() == filmId + 1);
    catalog.updateFilm(filmId, "DIP", 90);
    films.rejectWrites = true;
    bool rejectedWrite = false;
    try { catalog.addFilm("Rejected", 90); }
    catch (const ApplicationError& error) { assert(error.code() == ErrorCode::WriteFailed); rejectedWrite = true; }
    assert(rejectedWrite && films.nextId() == filmId + 1);
    rejectedWrite = false;
    try { catalog.updateFilm(filmId, "Rejected update", 90); }
    catch (const ApplicationError& error) { assert(error.code() == ErrorCode::WriteFailed); rejectedWrite = true; }
    assert(rejectedWrite && films.findById(filmId)->title() == "DIP");
    films.rejectWrites = false;
    LinkedList<Film> found;
    catalog.films("dip", found);
    assert(found.size() == 1 && (*found.begin()).id() == filmId);
    assert(rooms.insert(Auditorium(1, "Room", 1, 1)));
    assert(seats.insert(Seat(1, *rooms.findById(1), 1, 1)));
    assert(catalog.seatMap(1)->at(0, 0).seatId == 1);

    screenings.rejectWrites = true;
    rejectedWrite = false;
    try { schedule.add(filmId, 1, "2026-11-18 10:00", 50000); }
    catch (const ApplicationError& error) { assert(error.code() == ErrorCode::WriteFailed); rejectedWrite = true; }
    assert(rejectedWrite && screenings.empty());
    assert(screenings.nextId() == 1 && !screenings.isDirty());
    screenings.rejectWrites = false;
    const EntityId screeningId = schedule.add(filmId, 1, "2026-11-18 10:00", 50000);
    assert(screeningId == 1 && screenings.isDirty());
    assert(!sales.seatMap(screeningId)->at(0, 0).sold);

    screenings.markSaved();
    const Screening* originalScreening = screenings.findById(screeningId);
    screenings.rejectWrites = true;
    rejectedWrite = false;
    try { schedule.update(screeningId, filmId, 1, "2026-11-18 11:00", 60000); }
    catch (const ApplicationError& error) { assert(error.code() == ErrorCode::WriteFailed); rejectedWrite = true; }
    assert(rejectedWrite && screenings.findById(screeningId) == originalScreening);
    assert(originalScreening->startTime() == "2026-11-18 10:00"
           && originalScreening->ticketPrice() == 50000);
    assert(screenings.nextId() == screeningId + 1 && !screenings.isDirty());
    screenings.rejectWrites = false;
    schedule.update(screeningId, filmId, 1, "2026-11-18 11:00", 60000);
    assert(originalScreening->startTime() == "2026-11-18 11:00"
           && originalScreening->ticketPrice() == 60000 && screenings.isDirty());
    schedule.update(screeningId, filmId, 1, "2026-11-18 10:00", 50000);

    LinkedList<Screening> filtered;
    schedule.list("2026-11-18", filmId, 1, true, filtered);
    assert(filtered.size() == 1 && (*filtered.begin()).id() == screeningId);

    tickets.rejectWrites = true;
    rejectedWrite = false;
    try { sales.sell(screeningId, 1, true); }
    catch (const ApplicationError& error) { assert(error.code() == ErrorCode::WriteFailed); rejectedWrite = true; }
    assert(rejectedWrite && tickets.empty() && tickets.nextId() == 1 && !tickets.isDirty());
    assert(!sales.seatMap(screeningId)->at(0, 0).sold);
    tickets.rejectWrites = false;
    const EntityId ticketId = sales.sell(screeningId, 1, true);
    assert(ticketId == 1 && tickets.isDirty());
    assert(&screenings.findById(screeningId)->film() == films.findById(filmId));
    assert(&tickets.findById(ticketId)->seat() == seats.findById(1));

    LinkedList<const Film*> snapshot;
    films.list(snapshot);
    const Film* original = films.findById(filmId);
    assert(*snapshot.begin() == original);
    catalog.updateFilm(filmId, "Renamed", 90);
    assert(films.findById(filmId) == original && original->title() == "Renamed");
    catalog.films("dip", found);
    assert(found.empty());
    catalog.films("renamed", found);
    assert(found.size() == 1 && (*found.begin()).id() == filmId);
    catalog.films("", found);
    assert(found.size() == 1 && (*found.begin()).id() == filmId);
    assert(sales.find(ticketId).ticket.unitPrice() == 50000);
    assert(sales.revenue("2026-11-18").ticketCount == 1);
    assert(sales.seatMap(screeningId)->at(0, 0).sold);

    bool rejected = false;
    try { sales.sell(screeningId, 1, true); }
    catch (const ApplicationError& error) { assert(error.code() == ErrorCode::SeatAlreadySold); rejected = true; }
    assert(rejected);
    rejected = false;
    try { catalog.eraseFilm(filmId); }
    catch (const ApplicationError& error) { assert(error.code() == ErrorCode::FilmReferenced); rejected = true; }
    assert(rejected);

    // Marking only needs the injected CRUD contracts, not concrete storage.
    for (bool deletingRoom : {false, true}) {
        films.markSaved();
        rooms.markSaved();
        films.rejectWrites = !deletingRoom;
        rooms.rejectWrites = deletingRoom;
        rejected = false;
        try {
            if (deletingRoom) catalog.softDeleteRoom(1);
            else catalog.softDeleteFilm(filmId);
        } catch (const ApplicationError& error) { assert(error.code() == ErrorCode::WriteFailed); rejected = true; }
        assert(rejected && !films.isDirty() && !rooms.isDirty());
        assert(!films.findById(filmId)->isDeleted() && !rooms.findById(1)->isDeleted());
        films.rejectWrites = false;
        rooms.rejectWrites = false;
    }
    catalog.softDeleteFilm(filmId);
    catalog.softDeleteRoom(1); // UnusedRoomStorage throws if called.
    assert(films.findById(filmId) == original && original->isDeleted());
    assert(rooms.findById(1)->isDeleted());
    assert(&tickets.findById(ticketId)->seat() == seats.findById(1));
    catalog.films("renamed", found);
    assert(found.empty());
    catalog.films("renamed", found, true);
    assert(found.size() == 1);
    assert(sales.find(ticketId).sale.film.isDeleted());
    assert(sales.revenue("2026-11-18").ticketCount == 1);
}
