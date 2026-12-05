#include "repositories/RoomStorage.h"
#include "shared/errors/ApplicationError.h"

#include <stdexcept>

RoomStorage::RoomStorage(Repository<Auditorium>& rooms, Repository<Seat>& seats,
                         TicketRepository& tickets)
    : rooms_(rooms), seats_(seats), tickets_(tickets)
{
}

void RoomStorage::add(const Auditorium& room, const LinkedList<Seat>& seats)
{
    save(room, seats, true);
}

void RoomStorage::update(const Auditorium& room, const LinkedList<Seat>& seats)
{
    save(room, seats, false);
}

void RoomStorage::save(const Auditorium& room, const LinkedList<Seat>& newSeats, bool creating)
{
    // ponytail: stage the whole seat store for atomic writes; use per-room batches if data outgrows RAM.
    Repository<Seat> stagedSeats;
    for (const Seat& seat : seats_)
    {
        if (seat.auditoriumId() != room.id())
        {
            stagedSeats.insert(seat);
        }
    }
    for (const Seat& seat : newSeats)
    {
        if (!stagedSeats.insert(seat))
        {
            throw std::invalid_argument("Duplicate seat ID");
        }
    }
    // All allocating work finishes before changing the room or existing pointers.
    bool saved;
    if (creating)
    {
        saved = rooms_.insert(room);
    }
    else
    {
        saved = rooms_.update(room.id(), room);
    }
    if (!saved)
    {
        throw ApplicationError(ErrorCode::WriteFailed, "Room could not be saved");
    }
    const Auditorium& storedRoom = *rooms_.findById(room.id());
    for (const Seat& seat : stagedSeats)
    {
        if (seat.auditoriumId() == room.id())
        {
            const Seat replacement(seat.id(), storedRoom, seat.rowNumber(), seat.seatNumber());
            stagedSeats.update(seat.id(), replacement);
        }
    }
    tickets_.relinkSeats(stagedSeats);
    seats_.replaceWith(stagedSeats);
}
