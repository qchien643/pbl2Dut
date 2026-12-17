#pragma once

#include "entities/Ticket.h"
#include "repositories/IRepository.h"

class ITicketRepository : public IRepository<Ticket>
{
public:
    // Both IDs must be positive. Missing screenings have no sold seats.
    virtual bool isSeatSold(EntityId screeningId, EntityId seatId) const = 0;
    // Borrowed pointers; failure leaves result unchanged, like list().
    virtual void listByScreening(EntityId screeningId,
                                 LinkedList<const Ticket*>& result) const = 0;
    // insert/update return false on a conflicting pair, excluding the updated ticket itself.
};
