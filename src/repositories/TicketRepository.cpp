#include "TicketRepository.h"

#include <algorithm>
#include <stdexcept>

namespace {
using Posting = std::vector<const Ticket*>;

Posting::const_iterator seatPosition(const Posting& posting, EntityId seatId)
{
    return std::lower_bound(posting.begin(), posting.end(), seatId,
        [](const Ticket* ticket, EntityId id) { return ticket->seatId() < id; });
}

void removeTicket(HashTable<EntityId, Posting>& index, EntityId screeningId,
                  const Ticket* record)
{
    Posting& posting = *index.find(screeningId);
    posting.erase(std::find(posting.begin(), posting.end(), record));
    if (posting.empty())
    {
        index.erase(screeningId);
    }
}
}

bool TicketRepository::insert(const Ticket& value)
{
    if (findById(value.id()) != nullptr)
    {
        return false;
    }
    return writeIndexed(value, false);
}

bool TicketRepository::update(EntityId id, const Ticket& value)
{
    if (id != value.id())
    {
        throw std::invalid_argument("Cannot change an entity ID");
    }
    if (findById(id) == nullptr)
    {
        return false;
    }
    return writeIndexed(value, true);
}

bool TicketRepository::erase(EntityId id) noexcept
{
    const Ticket* record = findById(id);
    if (record == nullptr)
    {
        return false;
    }
    removeTicket(byScreening_, record->screeningId(), record);
    return Repository<Ticket, ITicketRepository>::erase(id);
}

void TicketRepository::replaceWith(TicketRepository& replacement) noexcept
{
    if (this != &replacement)
    {
        Repository<Ticket, ITicketRepository>::replaceWith(replacement);
        byScreening_.swap(replacement.byScreening_);
    }
}

bool TicketRepository::isSeatSold(EntityId screeningId, EntityId seatId) const
{
    field_validation::requirePositiveNumber(screeningId, "Screening ID");
    field_validation::requirePositiveNumber(seatId, "Seat ID");
    const Posting* posting = byScreening_.find(screeningId);
    if (posting == nullptr)
    {
        return false;
    }
    const auto position = seatPosition(*posting, seatId);
    return position != posting->end() && (*position)->seatId() == seatId;
}

void TicketRepository::listByScreening(EntityId screeningId,
                                      LinkedList<const Ticket*>& result) const
{
    field_validation::requirePositiveNumber(screeningId, "Screening ID");
    LinkedList<const Ticket*> found;
    const Posting* posting = byScreening_.find(screeningId);
    if (posting != nullptr)
    {
        for (const Ticket* ticket : *posting)
        {
            found.pushBack(ticket);
        }
    }
    result.swap(found);
}

bool TicketRepository::writeIndexed(const Ticket& value, bool updating)
{
    const EntityId screeningId = value.screeningId();
    const Posting* currentPosting = byScreening_.find(screeningId);
    if (currentPosting != nullptr)
    {
        const auto position = seatPosition(*currentPosting, value.seatId());
        if (position != currentPosting->end() && (*position)->seatId() == value.seatId()
            && (*position)->id() != value.id())
        {
            return false;
        }
    }
    const Ticket* previous = findById(value.id());
    const EntityId oldScreening = previous == nullptr ? 0 : previous->screeningId();
    try
    {
        if (currentPosting == nullptr)
        {
            byScreening_.insert(screeningId, {});
        }
        Posting& posting = *byScreening_.find(screeningId);
        if (posting.size() == posting.max_size())
        {
            throw std::length_error("Too many tickets in one screening");
        }
        if (posting.size() == posting.capacity())
        {
            const std::size_t capacity = posting.capacity();
            std::size_t nextCapacity = 1;
            if (capacity != 0)
            {
                nextCapacity = posting.max_size();
                if (capacity <= posting.max_size() / 2) nextCapacity = capacity * 2;
            }
            posting.reserve(nextCapacity);
        }
        // All allocating index work precedes the storage write.
        const bool saved = updating
            ? Repository<Ticket, ITicketRepository>::update(value.id(), value)
            : Repository<Ticket, ITicketRepository>::insert(value);
        if (!saved)
        {
            throw std::logic_error("Ticket changed during index preparation");
        }
    }
    catch (...)
    {
        const Posting* posting = byScreening_.find(screeningId);
        if (posting != nullptr && posting->empty())
        {
            byScreening_.erase(screeningId);
        }
        throw;
    }
    const Ticket* stored = findById(value.id());
    if (previous != nullptr)
    {
        // update kept the address but may have changed its sorting key.
        Posting& oldPosting = *byScreening_.find(oldScreening);
        oldPosting.erase(std::find(oldPosting.begin(), oldPosting.end(), previous));
        if (oldScreening != screeningId && oldPosting.empty())
        {
            byScreening_.erase(oldScreening);
        }
    }
    Posting& posting = *byScreening_.find(screeningId);
    posting.insert(seatPosition(posting, stored->seatId()), stored);
    return true;
}

void TicketRepository::relinkSeats(const IRepository<Seat>& seats) noexcept
{
    // ponytail: services preserve seat IDs; add checked relinking if direct repository edits become supported.
    for (const Ticket& ticket : *this)
    {
        Ticket* storedTicket = this->findMutableById(ticket.id());
        const Seat* replacementSeat = seats.findById(ticket.seatId());
        storedTicket->setSeat(*replacementSeat);
    }
}
