#pragma once

#include "entities/Screening.h"
#include "repositories/IRepository.h"

class IScreeningRepository : public IRepository<Screening>
{
public:
    ~IScreeningRepository() override = default;
    // Empty date / zero IDs disable filters. Borrowed pointers, no ordering guarantee.
    // Invalid input or allocation failure leaves result unchanged.
    virtual void filter(const std::string& date, EntityId filmId, EntityId roomId,
                        LinkedList<const Screening*>& result) const = 0;
};
