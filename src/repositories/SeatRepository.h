#pragma once

#include "repositories/ISeatRepository.h"
#include "repositories/Repository.h"

#include <vector>

class SeatRepository final : public Repository<Seat, ISeatRepository>
{
public:
    void listByRoom(EntityId roomId, LinkedList<const Seat*>& result) const override;
    bool insert(const Seat& value) override;
    bool update(EntityId id, const Seat& value) override;
    bool erase(EntityId id) noexcept override;
    void replaceWith(SeatRepository& replacement) noexcept;

private:
    bool writeIndexed(const Seat& value, const Seat* previous);
    void removeFromRoom(EntityId roomId, const Seat* seat) noexcept;

    // ponytail: unsorted groups; the seat map places seats by row and column.
    HashTable<EntityId, std::vector<const Seat*>> byRoom_;
};
