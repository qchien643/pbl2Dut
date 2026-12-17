#ifdef NDEBUG
#undef NDEBUG
#endif

#include "repositories/TicketRepository.h"
#include "entities/Film.h"
#include "entities/Auditorium.h"
#include "entities/Screening.h"

#include <cassert>
#include <cstdlib>
#include <iostream>
#include <new>

int allocationBudget = -1;
void* operator new(std::size_t size)
{
    if (allocationBudget == 0) throw std::bad_alloc();
    if (allocationBudget > 0) --allocationBudget;
    if (void* memory = std::malloc(size == 0 ? 1 : size)) return memory;
    throw std::bad_alloc();
}
void operator delete(void* memory) noexcept { std::free(memory); }
void operator delete(void* memory, std::size_t) noexcept { std::free(memory); }

void checkIndex(const TicketRepository& tickets)
{
    for (EntityId screening = 1; screening <= 12; ++screening)
    {
        LinkedList<const Ticket*> found;
        tickets.listByScreening(screening, found);
        std::size_t count = 0;
        EntityId lastSeat = 0;
        for (const Ticket* ticket : found)
        {
            assert(ticket == tickets.findById(ticket->id()));
            assert(ticket->screeningId() == screening && ticket->seatId() > lastSeat);
            lastSeat = ticket->seatId();
        }
        for (EntityId seat = 1; seat <= 12; ++seat)
        {
            bool sold = false;
            for (const Ticket& ticket : tickets)
                if (ticket.screeningId() == screening && ticket.seatId() == seat)
                { sold = true; ++count; }
            assert(tickets.isSeatSold(screening, seat) == sold);
        }
        assert(count == found.size());
    }
}

int main()
{
    const Film film(1, "Film", 90);
    const Auditorium room(1, "Room", 1, 12);
    std::vector<Seat> seats;
    std::vector<Screening> screenings;
    for (EntityId id = 1; id <= 12; ++id)
    {
        seats.emplace_back(id, room, 1, id);
        screenings.emplace_back(id, film, room, "2099-01-01 18:00", 50000);
    }
    TicketRepository tickets;
    EntityId id = 0;
    for (const Screening& screening : screenings)
        for (auto seat = seats.rbegin(); seat != seats.rend(); ++seat)
        {
            assert(tickets.insert(Ticket(++id, screening, *seat, "2099-01-01 10:00", 50000)));
            checkIndex(tickets); // Includes hash rehash and vector growth.
        }
    tickets.markSaved();
    assert(!tickets.insert(Ticket(200, screenings[0], seats[0], "2099-01-01 10:00", 50000)));
    assert(!tickets.isDirty() && tickets.nextId() == id + 1);
    assert(!tickets.update(1, Ticket(1, screenings[1], seats[0], "2099-01-01 10:00", 50000)));
    assert(!tickets.isDirty());
    assert(tickets.erase(2));
    assert(tickets.update(1, Ticket(1, screenings[0], seats[10], "2099-01-01 10:00", 50000)));
    assert(tickets.findById(1)->seatId() == 11);
    checkIndex(tickets);
    TicketRepository replacement;
    replacement.insert(Ticket(200, screenings[1], seats[0], "2099-01-01 10:00", 50000));
    tickets.replaceWith(replacement);
    checkIndex(tickets);
    checkIndex(replacement);
    tickets.markSaved();
    tickets.replaceWith(tickets);
    assert(!tickets.isDirty());

    LinkedList<const Ticket*> output;
    output.pushBack(tickets.findById(200));
    for (EntityId invalid : {EntityId(0), EntityId(-1)})
    {
        bool rejected = false;
        try { tickets.listByScreening(invalid, output); }
        catch (const std::invalid_argument&) { rejected = true; }
        assert(rejected && output.size() == 1 && *output.begin() == tickets.findById(200));
        rejected = false;
        try { tickets.isSeatSold(1, invalid); }
        catch (const std::invalid_argument&) { rejected = true; }
        assert(rejected);
    }
    allocationBudget = 0;
    bool failedQuery = false;
    try { tickets.listByScreening(2, output); }
    catch (const std::bad_alloc&) { failedQuery = true; }
    allocationBudget = -1;
    assert(failedQuery && output.size() == 1 && *output.begin() == tickets.findById(200));
    assert(tickets.update(200, Ticket(200, screenings[2], seats[1], "2099-01-01 10:00", 50000)));
    checkIndex(tickets);
    assert(tickets.erase(200) && !tickets.erase(200));
    checkIndex(tickets);
    assert(tickets.insert(Ticket(201, screenings[2], seats[1], "2099-01-01 10:00", 50000)));
    checkIndex(tickets);

    for (bool updating : {false, true})
    {
        bool reachedSuccess = false;
        for (int budget = 0; budget < 150; ++budget)
        {
            TicketRepository store;
            for (EntityId n = 1; n <= 8; ++n)
                store.insert(Ticket(n, screenings[n - 1], seats[0], "2099-01-01 10:00", 50000));
            store.markSaved();
            const Ticket* original = store.findById(1);
            const Ticket candidate(updating ? 1 : 9, screenings[8], seats[1],
                                   "2099-01-01 10:00", 90000);
            bool failed = false;
            allocationBudget = budget;
            try
            {
                assert(updating ? store.update(1, candidate) : store.insert(candidate));
            }
            catch (const std::bad_alloc&) { failed = true; }
            allocationBudget = -1;
            checkIndex(store);
            assert(store.findById(1) == original);
            if (failed)
            {
                assert(!store.isDirty() && store.nextId() == 9 && store.size() == 8);
                assert(original->screeningId() == 1 && original->seatId() == 1);
            }
            else { reachedSuccess = true; break; }
        }
        assert(reachedSuccess);
    }
    std::cout << "Ticket index agrees with direct scan; CRUD/replacement/rollback checked\n";
}
