#pragma once

#include "entities/Seat.h"
#include "repositories/IRepository.h"

class ISeatRepository : public IRepository<Seat>
{
public:
    // Positive room ID; a missing room yields an empty result.
    // Pointers are borrowed and failure leaves result unchanged, like list().
    virtual void listByRoom(EntityId roomId, LinkedList<const Seat*>& result) const = 0;
};
