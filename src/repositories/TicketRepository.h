#pragma once

#include "entities/Seat.h"
#include "entities/Ticket.h"
#include "repositories/Repository.h"
#include "repositories/ITicketRepository.h"

#include <vector>

class TicketRepository final : public Repository<Ticket, ITicketRepository>
{
public:
    bool insert(const Ticket& value) override;
    bool update(EntityId id, const Ticket& value) override;
    bool erase(EntityId id) noexcept override;
    void replaceWith(TicketRepository& replacement) noexcept;
    bool isSeatSold(EntityId screeningId, EntityId seatId) const override;
    void listByScreening(EntityId screeningId,
                         LinkedList<const Ticket*>& result) const override;

private:
    bool writeIndexed(const Ticket& value, bool updating);
    // Each posting borrows stored tickets and is sorted by unique seatId.
    HashTable<EntityId, std::vector<const Ticket*>> byScreening_;
    friend class RoomStorage;
    void relinkSeats(const IRepository<Seat>& seats) noexcept;
};

// Repository cung cấp CRUD chung; TicketService không cung cấp sửa/xóa vé đã bán.
