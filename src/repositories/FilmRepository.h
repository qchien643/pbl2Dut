#pragma once

#include "entities/Film.h"
#include "repositories/IFilmRepository.h"
#include "repositories/Repository.h"
#include "repositories/TrigramIndex.h"
#include "shared/data_structures/BloomFilter.h"

class FilmRepository final : public Repository<Film, IFilmRepository>
{
public:
    FilmRepository();
    bool insert(const Film& value) override;
    bool update(EntityId id, const Film& value) override;
    bool erase(EntityId id) noexcept override;
    bool titleExistsExact(const std::string& title, EntityId excludedId = 0) const override;
    void searchTitle(const std::string& query,
                     LinkedList<const Film*>& result) const override;
    // Reference scan for tests/benchmark; uses the same matcher as indexed search.
    void searchTitleSequential(const std::string& query,
                               LinkedList<const Film*>& result) const;
    void replaceWith(FilmRepository& replacement) noexcept;

private:
    bool writeIndexed(const Film& value, bool updating);
    TrigramIndex<Film> titleIndex_;
    BloomFilter titleBloom_;
};
