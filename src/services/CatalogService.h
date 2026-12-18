#pragma once

#include "entities/Auditorium.h"
#include "entities/Film.h"
#include "entities/Screening.h"
#include "entities/Seat.h"
#include "repositories/IRepository.h"
#include "repositories/IFilmRepository.h"
#include "repositories/ISeatRepository.h"
#include "repositories/IScreeningRepository.h"
#include "repositories/IRoomStorage.h"
#include "services/SeatMap.h"

#include <cstdint>
#include <memory>
#include <string>

class CatalogService
{
public:
    CatalogService(IFilmRepository& films,
                   IRepository<Auditorium>& rooms,
                   ISeatRepository& seats, const IScreeningRepository& screenings,
                   IRoomStorage& roomStorage);

    EntityId addFilm(std::string title, std::int64_t duration);
    void updateFilm(EntityId id, std::string title, std::int64_t duration);
    void softDeleteFilm(EntityId id);
    // Reject deletion while any screening references this film, including history.
    void eraseFilm(EntityId id);
    const Film& film(EntityId id) const;

    // Query results are copies; replace the output only after a successful query.
    void films(const std::string& titlePart, LinkedList<Film>& result,
               bool includeDeleted = false) const;

    EntityId addRoom(std::string name, std::int64_t rows, std::int64_t columns);
    void updateRoom(EntityId id, std::string name, std::int64_t rows, std::int64_t columns);
    void softDeleteRoom(EntityId id);
    // Reject rooms with screenings; otherwise delete their seats before the room.
    void eraseRoom(EntityId id);
    const Auditorium& room(EntityId id) const;

    void rooms(LinkedList<Auditorium>& result, bool includeDeleted = false) const;

    std::unique_ptr<SeatMap> seatMap(EntityId roomId) const;
    // Shared room-layout rule; TicketService adds screening-specific sold status.
    static std::unique_ptr<SeatMap> makeRoomSeatMap(const Auditorium& room,
                                                  const ISeatRepository& seats);

private:
    void requireUniqueFilmTitle(const Film& candidate) const;
    void requireUniqueRoomName(const Auditorium& candidate) const;
    bool filmReferenced(EntityId id) const;
    void requireRoomUnused(EntityId id) const;
    void prepareSeats(LinkedList<Seat>& newSeats, const Auditorium& room) const;

    IFilmRepository& films_;
    IRepository<Auditorium>& rooms_;
    ISeatRepository& seats_;
    const IScreeningRepository& screenings_;
    IRoomStorage& roomStorage_;
};
