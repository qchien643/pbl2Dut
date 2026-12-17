#pragma once

#include "entities/Auditorium.h"
#include "entities/Film.h"
#include "entities/Screening.h"
#include "entities/Seat.h"
#include "entities/Ticket.h"
#include "repositories/IRepository.h"
#include "repositories/ITicketRepository.h"
#include "repositories/IScreeningRepository.h"
#include "services/SeatMap.h"
#include "shared/helpers/DateTimeHelper.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

// ponytail: borrowed results for immediate use; use value snapshots if they must outlive storage.
// Erase/replacement/destruction invalidates references; copying a result still borrows the same entities.
// Refresh after edits: endTime is calculated at query time, not updated with the screening.
struct SaleDetails
{
    const Film& film;
    const Auditorium& room;
    const Screening& screening;
    const Seat& seat;
    std::string endTime;
};

struct TicketDetails
{
    const Ticket& ticket; // Same borrowed lifetime as SaleDetails.
    SaleDetails sale;
};

struct DailyRevenue
{
    std::size_t ticketCount = 0;
    std::int64_t amount = 0;
};

class TicketService
{
public:
    TicketService(const IRepository<Seat>& seats, const IScreeningRepository& screenings,
                  ITicketRepository& tickets, date_time::Clock clock = date_time::localMinuteNow);

    // Sold tickets cannot be edited/deleted through the application's service API.

    SaleDetails preview(EntityId screeningId, EntityId seatId) const;
    EntityId sell(EntityId screeningId, EntityId seatId, bool cashConfirmed);
    TicketDetails find(EntityId ticketId) const;
    std::unique_ptr<SeatMap> seatMap(EntityId screeningId) const;
    DailyRevenue revenue(const std::string& saleDate) const;

    void listBySaleDate(const std::string& saleDate, LinkedList<TicketDetails>& result) const;

private:
    SaleDetails details(EntityId screeningId, EntityId seatId) const;
    void requireAvailable(const SaleDetails& sale, const std::string& now) const;

    const IRepository<Seat>& seats_;
    const IScreeningRepository& screenings_;
    ITicketRepository& tickets_;
    date_time::Clock clock_;
};
