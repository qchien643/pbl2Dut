#include "TicketRepository.h"

void TicketRepository::relinkSeats(const Repository<Seat>& seats) noexcept
{
    // ponytail: services preserve seat IDs; add checked relinking if direct repository edits become supported.
    for (const Ticket& ticket : *this)
    {
        Ticket* storedTicket = this->findMutableById(ticket.id());
        const Seat* replacementSeat = seats.findById(ticket.seatId());
        storedTicket->setSeat(*replacementSeat);
    }
}
