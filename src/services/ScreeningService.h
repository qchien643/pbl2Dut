#pragma once

#include "entities/Auditorium.h"
#include "entities/Film.h"
#include "entities/Screening.h"
#include "entities/Ticket.h"
#include "repositories/IRepository.h"
#include "repositories/IFilmRepository.h"
#include "repositories/IScreeningRepository.h"
#include "shared/helpers/DateTimeHelper.h"

#include <cstdint>
#include <string>

class ScreeningService
{
public:
    ScreeningService(const IFilmRepository& films, const IRepository<Auditorium>& rooms,
                     IScreeningRepository& screenings, const IRepository<Ticket>& tickets,
                     date_time::Clock clock = date_time::localMinuteNow);

    EntityId add(EntityId filmId, EntityId roomId, std::string startTime, std::int64_t price);
    void update(EntityId id, EntityId filmId, EntityId roomId,
                std::string startTime, std::int64_t price);
    // Sold tickets preserve their screening; elapsed time does not lift this rule.
    void erase(EntityId id);
    const Screening& find(EntityId id) const;
    std::string endTime(EntityId id) const;
    static std::string endTime(const Screening& screening);

    // Empty date and zero IDs mean no filter. Replace result with matching records.
    void list(const std::string& date, EntityId filmId, EntityId roomId,
              bool futureOnly, LinkedList<Screening>& result) const;

private:
    void validate(const Screening& candidate) const;
    void requireNoTickets(EntityId id) const;
    static void validateFilters(const std::string& date, EntityId filmId, EntityId roomId);

    const IFilmRepository& films_;
    const IRepository<Auditorium>& rooms_;
    IScreeningRepository& screenings_;
    const IRepository<Ticket>& tickets_;
    date_time::Clock clock_;
};
