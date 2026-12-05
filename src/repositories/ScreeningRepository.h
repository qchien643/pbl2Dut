#pragma once

#include "repositories/IScreeningRepository.h"
#include "repositories/Repository.h"
#include "shared/data_structures/HashTable.h"

#include <vector>

class ScreeningRepository final : public Repository<Screening, IScreeningRepository>
{
public:
    bool insert(const Screening& value) override;
    bool update(EntityId id, const Screening& value) override;
    bool erase(EntityId id) noexcept override;
    void replaceWith(ScreeningRepository& replacement) noexcept;
    void filter(const std::string& date, EntityId filmId, EntityId roomId,
                LinkedList<const Screening*>& result) const override;
    // Same predicates and output; retained as the benchmark reference.
    void filterSequential(const std::string& date, EntityId filmId, EntityId roomId,
                          LinkedList<const Screening*>& result) const;

private:
    bool writeIndexed(const Screening& value, bool updating);
    // ponytail: equality filters only; add a range index if date-range filtering is introduced.
    // Dates use integer YYYYMMDD keys, avoiding string allocation during erase.
    HashTable<EntityId, std::vector<const Screening*>> byDate_;
    HashTable<EntityId, std::vector<const Screening*>> byFilm_;
    HashTable<EntityId, std::vector<const Screening*>> byRoom_;
};
