#include "repositories/SeatRepository.h"

#include <algorithm>
#include <stdexcept>

void SeatRepository::listByRoom(EntityId roomId, LinkedList<const Seat*>& result) const
{
    field_validation::requirePositiveNumber(roomId, "Room ID");
    LinkedList<const Seat*> found;
    const auto* seats = byRoom_.find(roomId);
    if (seats != nullptr)
    {
        for (const Seat* seat : *seats)
        {
            found.pushBack(seat);
        }
    }
    result.swap(found);
}

bool SeatRepository::insert(const Seat& value)
{
    if (findById(value.id()) != nullptr)
    {
        return false;
    }
    return writeIndexed(value, nullptr);
}

bool SeatRepository::update(EntityId id, const Seat& value)
{
    if (id != value.id())
    {
        throw std::invalid_argument("Cannot change an entity ID");
    }
    const Seat* previous = findById(id);
    if (previous == nullptr)
    {
        return false;
    }
    if (previous->auditoriumId() == value.auditoriumId())
    {
        // Rebinding to a room with the same ID keeps the index key and node address.
        return Repository<Seat, ISeatRepository>::update(id, value);
    }
    return writeIndexed(value, previous);
}

bool SeatRepository::erase(EntityId id) noexcept
{
    const Seat* seat = findById(id);
    if (seat == nullptr)
    {
        return false;
    }
    removeFromRoom(seat->auditoriumId(), seat);
    return Repository<Seat, ISeatRepository>::erase(id);
}

void SeatRepository::replaceWith(SeatRepository& replacement) noexcept
{
    if (this != &replacement)
    {
        Repository<Seat, ISeatRepository>::replaceWith(replacement);
        byRoom_.swap(replacement.byRoom_);
    }
}

bool SeatRepository::writeIndexed(const Seat& value, const Seat* previous)
{
    const EntityId roomId = value.auditoriumId();
    const EntityId oldRoomId = previous == nullptr ? 0 : previous->auditoriumId();
    if (byRoom_.find(roomId) == nullptr)
    {
        byRoom_.insert(roomId, {});
    }
    auto& destination = *byRoom_.find(roomId);
    const auto originalSize = destination.size();
    try
    {
        // Allocate a slot before changing the main store; publish only after success.
        destination.push_back(nullptr);
        const bool saved = previous == nullptr
            ? Repository<Seat, ISeatRepository>::insert(value)
            : Repository<Seat, ISeatRepository>::update(value.id(), value);
        if (!saved)
        {
            throw std::logic_error("Seat changed during index preparation");
        }
    }
    catch (...)
    {
        if (destination.size() > originalSize)
        {
            destination.pop_back();
        }
        if (destination.empty())
        {
            byRoom_.erase(roomId);
        }
        throw;
    }

    destination.back() = findById(value.id());
    if (previous != nullptr)
    {
        removeFromRoom(oldRoomId, previous);
    }
    return true;
}

void SeatRepository::removeFromRoom(EntityId roomId, const Seat* seat) noexcept
{
    auto& seats = *byRoom_.find(roomId);
    seats.erase(std::find(seats.begin(), seats.end(), seat));
    if (seats.empty())
    {
        byRoom_.erase(roomId);
    }
}
