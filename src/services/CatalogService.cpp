#include "services/CatalogService.h"
#include "shared/errors/ApplicationError.h"

#include <limits>
#include <stdexcept>

CatalogService::CatalogService(IFilmRepository& films,
                               IRepository<Auditorium>& rooms,
                               ISeatRepository& seats, const IScreeningRepository& screenings,
                               IRoomStorage& roomStorage)
    : films_(films), rooms_(rooms), seats_(seats),
      screenings_(screenings), roomStorage_(roomStorage)
{
}

EntityId CatalogService::addFilm(std::string title, std::int64_t duration)
{
    const EntityId id = films_.nextId();
    const Film candidate(id, title, duration);
    requireUniqueFilmTitle(candidate);
    if (!films_.insert(candidate))
    {
        throw ApplicationError(ErrorCode::WriteFailed, "Film insert failed");
    }
    return id;
}

void CatalogService::updateFilm(EntityId id, std::string title, std::int64_t duration)
{
    const Film& currentFilm = film(id);
    const Film candidate(id, title, duration, currentFilm.isDeleted());
    const bool durationChanged = currentFilm.durationMinutes() != duration;
    if (durationChanged && filmReferenced(id))
    {
        throw ApplicationError(ErrorCode::FilmDurationLocked, "Cannot change duration of a scheduled film");
    }
    requireUniqueFilmTitle(candidate);
    if (!films_.update(id, candidate))
    {
        throw ApplicationError(ErrorCode::WriteFailed, "Film update failed");
    }
}

void CatalogService::softDeleteFilm(EntityId id)
{
    const Film& current = film(id);
    if (current.isDeleted())
    {
        return;
    }
    const Film replacement(id, current.title(), current.durationMinutes(), true);
    if (!films_.update(id, replacement))
    {
        throw ApplicationError(ErrorCode::WriteFailed, "Film update failed");
    }
}

void CatalogService::eraseFilm(EntityId id)
{
    film(id);
    if (filmReferenced(id))
    {
        throw ApplicationError(ErrorCode::FilmReferenced, "Film is referenced by screenings");
    }
    films_.erase(id);
}

const Film& CatalogService::film(EntityId id) const
{
    if (id <= 0)
    {
        throw std::invalid_argument("ID must be positive");
    }
    const Film* film = films_.findById(id);
    if (film == nullptr)
    {
        throw ApplicationError(ErrorCode::NotFound, "Record not found");
    }
    return *film;
}

void CatalogService::films(const std::string& titlePart, LinkedList<Film>& result,
                           bool includeDeleted) const
{
    LinkedList<Film> matches;
    LinkedList<const Film*> records;
    if (titlePart.empty())
    {
        films_.list(records);
    }
    else
    {
        films_.searchTitle(titlePart, records);
    }
    for (const Film* record : records)
    {
        if (includeDeleted || !record->isDeleted())
        {
            matches.pushBack(*record);
        }
    }
    result.swap(matches);
}

EntityId CatalogService::addRoom(std::string name, std::int64_t rows, std::int64_t columns)
{
    const EntityId id = rooms_.nextId();
    const Auditorium candidate(id, name, rows, columns);
    requireUniqueRoomName(candidate);
    LinkedList<Seat> newSeats;
    prepareSeats(newSeats, candidate);
    roomStorage_.add(candidate, newSeats);
    return id;
}

void CatalogService::updateRoom(EntityId id, std::string name,
                                std::int64_t rows, std::int64_t columns)
{
    requireRoomUnused(id);
    const Auditorium candidate(id, name, rows, columns, room(id).isDeleted());
    requireUniqueRoomName(candidate);
    LinkedList<Seat> newSeats;
    prepareSeats(newSeats, candidate);
    roomStorage_.update(candidate, newSeats);
}

void CatalogService::softDeleteRoom(EntityId id)
{
    const Auditorium& current = room(id);
    if (current.isDeleted())
    {
        return;
    }
    const Auditorium replacement(id, current.name(), current.rowCount(), current.seatsPerRow(), true);
    if (!rooms_.update(id, replacement))
    {
        throw ApplicationError(ErrorCode::WriteFailed, "Room update failed");
    }
}

void CatalogService::eraseRoom(EntityId id)
{
    requireRoomUnused(id);
    LinkedList<const Seat*> records;
    seats_.list(records);
    for (const Seat* record : records)
    {
        const Seat& seat = *record;
        if (seat.auditoriumId() == id)
        {
            seats_.erase(seat.id());
        }
    }
    rooms_.erase(id);
}

const Auditorium& CatalogService::room(EntityId id) const
{
    if (id <= 0)
    {
        throw std::invalid_argument("ID must be positive");
    }
    const Auditorium* room = rooms_.findById(id);
    if (room == nullptr)
    {
        throw ApplicationError(ErrorCode::NotFound, "Record not found");
    }
    return *room;
}

void CatalogService::rooms(LinkedList<Auditorium>& result, bool includeDeleted) const
{
    LinkedList<Auditorium> matches;
    LinkedList<const Auditorium*> records;
    rooms_.list(records);
    for (const Auditorium* record : records)
    {
        const Auditorium& room = *record;
        if (includeDeleted || !room.isDeleted())
        {
            matches.pushBack(room);
        }
    }
    result.swap(matches);
}

std::unique_ptr<SeatMap> CatalogService::seatMap(EntityId roomId) const
{
    const Auditorium& auditorium = room(roomId);
    return makeRoomSeatMap(auditorium, seats_);
}

std::unique_ptr<SeatMap> CatalogService::makeRoomSeatMap(const Auditorium& room,
                                                       const ISeatRepository& seats)
{
    LinkedList<const Seat*> roomSeats;
    seats.listByRoom(room.id(), roomSeats);
    if (roomSeats.size() != static_cast<std::uint64_t>(room.capacity()))
    {
        throw std::invalid_argument("Incomplete room seats");
    }
    for (const Seat* seat : roomSeats)
    {
        if (seat == nullptr || &seat->auditorium() != &room)
        {
            throw std::invalid_argument("Seat references a different room object");
        }
    }
    return makeSeatMap(room.rowCount(), room.seatsPerRow(), roomSeats);
}

// ponytail: compare names exactly; add Unicode normalization if case-insensitive names are required.
void CatalogService::requireUniqueFilmTitle(const Film& candidate) const
{
    if (films_.titleExistsExact(candidate.title(), candidate.id()))
    {
        throw ApplicationError(ErrorCode::FilmTitleExists, "Film title already exists");
    }
}

void CatalogService::requireUniqueRoomName(const Auditorium& candidate) const
{
    LinkedList<const Auditorium*> records;
    rooms_.list(records);
    for (const Auditorium* room : records)
    {
        if (room->id() != candidate.id() && room->name() == candidate.name())
        {
            throw ApplicationError(ErrorCode::RoomNameExists, "Room name already exists");
        }
    }
}

bool CatalogService::filmReferenced(EntityId id) const
{
    LinkedList<const Screening*> records;
    screenings_.list(records);
    for (const Screening* record : records)
    {
        const Screening& screening = *record;
        if (screening.filmId() == id)
        {
            return true;
        }
    }
    return false;
}

void CatalogService::requireRoomUnused(EntityId id) const
{
    room(id);
    LinkedList<const Screening*> records;
    screenings_.list(records);
    for (const Screening* record : records)
    {
        const Screening& screening = *record;
        if (screening.auditoriumId() == id)
        {
            throw ApplicationError(ErrorCode::RoomReferenced, "Room is referenced by screenings");
        }
    }
}

void CatalogService::prepareSeats(LinkedList<Seat>& newSeats, const Auditorium& room) const
{
    const EntityId firstSeatId = seats_.nextId();
    if (room.capacity() - 1 > std::numeric_limits<EntityId>::max() - firstSeatId)
    {
        throw std::overflow_error("Seat IDs exhausted");
    }
    for (std::int64_t offset = 0; offset < room.capacity(); ++offset)
    {
        const EntityId seatId = firstSeatId + offset;
        const std::int64_t row = offset / room.seatsPerRow() + 1;
        const std::int64_t column = offset % room.seatsPerRow() + 1;
        const Seat seat(seatId, room, row, column);
        newSeats.pushBack(seat);
    }
}
