#pragma once

#include "entities/Film.h"
#include "repositories/IRepository.h"

#include <string>

class IFilmRepository : public IRepository<Film>
{
public:
    ~IFilmRepository() override = default;
    // Exact, case-sensitive query. title is a validated, trimmed Film::title().
    // excludedId = 0 includes every record; updates exclude their own ID.
    virtual bool titleExistsExact(const std::string& title, EntityId excludedId = 0) const = 0;
    // Borrowed read-only pointers. A failed query leaves result unchanged.
    virtual void searchTitle(const std::string& query,
                             LinkedList<const Film*>& result) const = 0;
};
