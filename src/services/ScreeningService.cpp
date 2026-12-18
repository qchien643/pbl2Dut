#include "services/ScreeningService.h"
#include "shared/errors/ApplicationError.h"

#include "shared/helpers/DateTimeHelper.h"

#include <stdexcept>

ScreeningService::ScreeningService(const IFilmRepository& films,
                                   const IRepository<Auditorium>& rooms,
                                   IScreeningRepository& screenings,
                                   const IRepository<Ticket>& tickets, date_time::Clock clock)
    : films_(films), rooms_(rooms), screenings_(screenings), tickets_(tickets), clock_(clock)
{
    if (clock_ == nullptr)
    {
        throw std::invalid_argument("Clock is required");
    }
}

EntityId ScreeningService::add(EntityId filmId, EntityId roomId,
                               std::string startTime, std::int64_t price)
{
    if (filmId <= 0 || roomId <= 0)
    {
        throw std::invalid_argument("ID must be positive");
    }
    const Film* film = films_.findById(filmId);
    const Auditorium* room = rooms_.findById(roomId);
    if (film == nullptr || room == nullptr)
    {
        throw ApplicationError(ErrorCode::NotFound, "Record not found");
    }
    if (film->isDeleted() || room->isDeleted())
    {
        throw ApplicationError(ErrorCode::DeletedScreeningParent, "Cannot use a deleted film or room for a new screening");
    }
    const EntityId id = screenings_.nextId();
    const Screening candidate(id, *film, *room, startTime, price);
    validate(candidate);
    if (!screenings_.insert(candidate))
    {
        throw ApplicationError(ErrorCode::WriteFailed, "Screening insert failed");
    }
    return id;
}

void ScreeningService::update(EntityId id, EntityId filmId, EntityId roomId,
                              std::string startTime, std::int64_t price)
{
    requireNoTickets(id);
    if (filmId <= 0 || roomId <= 0)
    {
        throw std::invalid_argument("ID must be positive");
    }
    const Film* film = films_.findById(filmId);
    const Auditorium* room = rooms_.findById(roomId);
    if (film == nullptr || room == nullptr)
    {
        throw ApplicationError(ErrorCode::NotFound, "Record not found");
    }
    const Screening& current = find(id);
    if ((filmId != current.filmId() && film->isDeleted())
        || (roomId != current.auditoriumId() && room->isDeleted()))
    {
        throw ApplicationError(ErrorCode::DeletedScreeningParent, "Cannot switch to a deleted film or room");
    }
    const Screening candidate(id, *film, *room, startTime, price);
    validate(candidate);
    if (!screenings_.update(id, candidate))
    {
        throw ApplicationError(ErrorCode::WriteFailed, "Screening update failed");
    }
}

void ScreeningService::erase(EntityId id)
{
    requireNoTickets(id);
    screenings_.erase(id);
}

const Screening& ScreeningService::find(EntityId id) const
{
    if (id <= 0)
    {
        throw std::invalid_argument("ID must be positive");
    }
    const Screening* screening = screenings_.findById(id);
    if (screening == nullptr)
    {
        throw ApplicationError(ErrorCode::NotFound, "Record not found");
    }
    return *screening;
}

std::string ScreeningService::endTime(EntityId id) const
{
    return endTime(find(id));
}

std::string ScreeningService::endTime(const Screening& screening)
{
    const std::int64_t start = date_time::toMinutes(screening.startTime());
    const std::int64_t end = date_time::addMinutes(start, screening.film().durationMinutes());
    return date_time::fromMinutes(end);
}

void ScreeningService::list(const std::string& date, EntityId filmId, EntityId roomId,
                           bool futureOnly, LinkedList<Screening>& result) const
{
    validateFilters(date, filmId, roomId);
    std::string now;
    if (futureOnly)
    {
        now = clock_();
        date_time::validateDateTime(now);
    }
    LinkedList<Screening> matches;
    LinkedList<const Screening*> records;
    screenings_.filter(date, filmId, roomId, records);
    for (const Screening* record : records)
    {
        const Screening& screening = *record;
        if (futureOnly && screening.startTime() <= now)
        {
            continue;
        }
        matches.pushBack(screening);
    }
    result.swap(matches);
}

void ScreeningService::validate(const Screening& candidate) const
{
    const int cleanupMinutes = 15;
    const std::int64_t candidateStartMinute = date_time::toMinutes(candidate.startTime());
    const std::int64_t candidateEndMinute = date_time::addMinutes(
        candidateStartMinute, candidate.film().durationMinutes());
    const std::int64_t candidateReservedUntil = date_time::addMinutes(candidateEndMinute, cleanupMinutes);
    LinkedList<const Screening*> records;
    screenings_.filter("", 0, candidate.auditoriumId(), records);
    for (const Screening* record : records)
    {
        const Screening& existing = *record;
        if (existing.id() == candidate.id() || &existing.auditorium() != &candidate.auditorium())
        {
            continue;
        }
        const std::int64_t existingStartMinute = date_time::toMinutes(existing.startTime());
        const std::int64_t existingEndMinute = date_time::addMinutes(
            existingStartMinute, existing.film().durationMinutes());
        const std::int64_t existingReservedUntil = date_time::addMinutes(existingEndMinute, cleanupMinutes);
        // Half-open intervals: a screening may start exactly when the room is released.
        if (candidateStartMinute < existingReservedUntil && existingStartMinute < candidateReservedUntil)
        {
            throw ApplicationError(ErrorCode::ScreeningOverlap, "Screening overlaps another room booking");
        }
    }
    const std::string currentTime = clock_();
    const std::int64_t now = date_time::toMinutes(currentTime);
    if (candidateStartMinute <= now)
    {
        throw ApplicationError(ErrorCode::ScreeningNotFuture, "Screening must start in the future");
    }
}

void ScreeningService::requireNoTickets(EntityId id) const
{
    const Screening& screening = find(id);
    LinkedList<const Ticket*> records;
    tickets_.list(records);
    for (const Ticket* record : records)
    {
        const Ticket& ticket = *record;
        if (&ticket.screening() == &screening)
        {
            throw ApplicationError(ErrorCode::ScreeningHasTickets, "Screening already has tickets");
        }
    }
}

void ScreeningService::validateFilters(const std::string& date,
                                       EntityId filmId, EntityId roomId)
{
    if (!date.empty())
    {
        date_time::validateDate(date);
    }
    if (filmId < 0 || roomId < 0)
    {
        throw std::invalid_argument("Filter IDs must not be negative");
    }
}
