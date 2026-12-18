#include "services/TicketService.h"
#include "services/CatalogService.h"
#include "services/ScreeningService.h"
#include "shared/errors/ApplicationError.h"

#include "shared/helpers/DateTimeHelper.h"

#include <limits>
#include <stdexcept>

namespace {
void requireNotStarted(const Screening& screening, const std::string& now)
{
    date_time::validateDateTime(now);
    if (now >= screening.startTime())
    {
        throw ApplicationError(ErrorCode::ScreeningStarted, "Screening has already started");
    }
}

void requireCashConfirmed(bool cashConfirmed)
{
    if (!cashConfirmed)
    {
        throw ApplicationError(ErrorCode::CashConfirmationRequired, "Cash confirmation is required");
    }
}
}

TicketService::TicketService(const ISeatRepository& seats,
                             const IScreeningRepository& screenings,
                             ITicketRepository& tickets, date_time::Clock clock)
    : seats_(seats), screenings_(screenings), tickets_(tickets), clock_(clock)
{
    if (clock_ == nullptr)
    {
        throw std::invalid_argument("Clock is required");
    }
}

void TicketService::checkSaleTime(const Screening& screening) const
{
    requireNotStarted(screening, clock_());
}

SaleDetails TicketService::preview(EntityId screeningId, EntityId seatId) const
{
    SaleDetails sale = details(findScreening(screeningId), seatId);
    const std::string now = clock_();
    requireAvailable(sale, now);
    return sale;
}

EntityId TicketService::sell(EntityId screeningId, EntityId seatId, bool cashConfirmed)
{
    requireCashConfirmed(cashConfirmed);
    return sellConfirmed(findScreening(screeningId), seatId);
}

EntityId TicketService::sell(const Screening& screening, EntityId seatId, bool cashConfirmed)
{
    requireCashConfirmed(cashConfirmed);
    return sellConfirmed(screening, seatId);
}

EntityId TicketService::sellConfirmed(const Screening& screening, EntityId seatId)
{
    const SaleDetails sale = details(screening, seatId);
    const std::string now = clock_();
    requireAvailable(sale, now);
    const EntityId id = tickets_.nextId();
    const std::int64_t price = sale.screening.ticketPrice();
    const Ticket ticket(id, sale.screening, sale.seat, now, price);
    if (!tickets_.insert(ticket))
    {
        throw ApplicationError(ErrorCode::WriteFailed, "Ticket insert failed");
    }
    return id;
}

TicketDetails TicketService::find(EntityId ticketId) const
{
    if (ticketId <= 0)
    {
        throw std::invalid_argument("ID must be positive");
    }
    const Ticket* ticket = tickets_.findById(ticketId);
    if (ticket == nullptr)
    {
        throw ApplicationError(ErrorCode::NotFound, "Record not found");
    }
    SaleDetails sale = details(findScreening(ticket->screeningId()), ticket->seatId());
    TicketDetails result{*ticket, sale};
    return result;
}

std::unique_ptr<SeatMap> TicketService::seatMap(EntityId screeningId) const
{
    return seatMap(findScreening(screeningId));
}

std::unique_ptr<SeatMap> TicketService::seatMap(const Screening& screening) const
{
    const Auditorium& room = screening.auditorium();
    std::unique_ptr<SeatMap> result = CatalogService::makeRoomSeatMap(room, seats_);
    LinkedList<const Ticket*> records;
    tickets_.listByScreening(screening.id(), records);
    for (const Ticket* record : records)
    {
        const Ticket& ticket = *record;
        if (&ticket.screening() != &screening)
        {
            continue;
        }
        const Seat& seat = ticket.seat();
        if (&seat.auditorium() != &room)
        {
            throw std::invalid_argument("Ticket seat belongs to another room");
        }
        SeatStatus& cell = seatMapCell(*result, seat);
        if (cell.sold)
        {
            throw std::invalid_argument("Duplicate screening-seat ticket");
        }
        cell.sold = true;
    }
    return result;
}

DailyRevenue TicketService::revenue(const std::string& saleDate) const
{
    date_time::validateDate(saleDate);
    DailyRevenue result;
    LinkedList<const Ticket*> records;
    tickets_.list(records);
    for (const Ticket* record : records)
    {
        const Ticket& ticket = *record;
        if (ticket.soldAt().compare(0, 10, saleDate) != 0)
        {
            continue;
        }
        if (ticket.unitPrice() > std::numeric_limits<std::int64_t>::max() - result.amount
            || result.ticketCount == std::numeric_limits<std::size_t>::max())
        {
            throw std::overflow_error("Revenue total overflow");
        }
        ++result.ticketCount;
        result.amount += ticket.unitPrice();
    }
    return result;
}

void TicketService::listBySaleDate(const std::string& saleDate,
                                  LinkedList<TicketDetails>& result) const
{
    date_time::validateDate(saleDate);
    LinkedList<TicketDetails> matches;
    LinkedList<const Ticket*> records;
    tickets_.list(records);
    for (const Ticket* record : records)
    {
        const Ticket& ticket = *record;
        if (ticket.soldAt().compare(0, 10, saleDate) == 0)
        {
            const TicketDetails ticketDetails = find(ticket.id());
            matches.pushBack(ticketDetails);
        }
    }
    result.swap(matches);
}

const Screening& TicketService::findScreening(EntityId id) const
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

SaleDetails TicketService::details(const Screening& screening, EntityId seatId) const
{
    if (seatId <= 0)
    {
        throw std::invalid_argument("ID must be positive");
    }
    const Seat* seat = seats_.findById(seatId);
    if (seat == nullptr)
    {
        throw ApplicationError(ErrorCode::NotFound, "Record not found");
    }
    const Auditorium& room = screening.auditorium();
    if (&seat->auditorium() != &room
        || seat->rowNumber() > room.rowCount() || seat->seatNumber() > room.seatsPerRow())
    {
        throw ApplicationError(ErrorCode::InvalidScreeningSeat, "Seat does not belong to screening room");
    }

    const std::string endTime = ScreeningService::endTime(screening);
    SaleDetails result{screening.film(), room, screening, *seat, endTime};
    return result;
}

void TicketService::requireAvailable(const SaleDetails& sale, const std::string& now) const
{
    requireNotStarted(sale.screening, now);
    if (tickets_.isSeatSold(sale.screening.id(), sale.seat.id()))
    {
        throw ApplicationError(ErrorCode::SeatAlreadySold, "Seat is already sold");
    }
}
