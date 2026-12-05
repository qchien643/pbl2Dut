#include "repositories/ScreeningRepository.h"
#include "shared/helpers/DateTimeHelper.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace {
using Posting = std::vector<const Screening*>;
using Index = HashTable<EntityId, Posting>;

// Input is already a validated ISO date or datetime.
EntityId dateKey(const std::string& date)
{
    EntityId key = 0;
    for (std::size_t i = 0; i < 10; ++i)
    {
        if (i != 4 && i != 7)
        {
            key = key * 10 + date[i] - '0';
        }
    }
    return key;
}

void validateFilters(const std::string& date, EntityId filmId, EntityId roomId)
{
    if (!date.empty())
    {
        date_time::validateDate(date);
    }
    if (filmId < 0 || roomId < 0)
    {
        throw std::invalid_argument("Filter IDs must not be negative");
    }
}

bool matches(const Screening& value, const std::string& date, EntityId filmId, EntityId roomId)
{
    return (date.empty() || value.startTime().compare(0, 10, date) == 0)
        && (filmId == 0 || value.filmId() == filmId)
        && (roomId == 0 || value.auditoriumId() == roomId);
}

void discardEmptyPosting(Index& index, EntityId key)
{
    const Posting* posting = index.find(key);
    if (posting != nullptr && posting->empty())
    {
        index.erase(key);
    }
}

void reservePosting(Index& index, EntityId key)
{
    if (index.find(key) == nullptr)
    {
        index.insert(key, {});
    }
    Posting& posting = *index.find(key);
    // Geometric growth; reserve(size + 1) alone would make bulk loading quadratic.
    if (posting.size() == posting.capacity())
    {
        posting.reserve(posting.empty() ? 1 : posting.size() * 2);
    }
}

void removeFromPosting(Index& index, EntityId key, const Screening* record)
{
    Posting& posting = *index.find(key);
    posting.erase(std::find(posting.begin(), posting.end(), record));
    discardEmptyPosting(index, key);
}

void commitPosting(Index& index, EntityId oldKey, EntityId newKey, const Screening* record)
{
    if (oldKey == newKey)
    {
        return;
    }
    if (oldKey != 0)
    {
        removeFromPosting(index, oldKey, record);
    }
    index.find(newKey)->push_back(record); // Capacity prepared before storage changes.
}
}

bool ScreeningRepository::insert(const Screening& value)
{
    if (findById(value.id()) != nullptr)
    {
        return false;
    }
    return writeIndexed(value, false);
}

bool ScreeningRepository::update(EntityId id, const Screening& value)
{
    if (id != value.id())
    {
        throw std::invalid_argument("Cannot change an entity ID");
    }
    if (findById(id) == nullptr)
    {
        return false;
    }
    return writeIndexed(value, true);
}

bool ScreeningRepository::erase(EntityId id) noexcept
{
    const Screening* record = findById(id);
    if (record == nullptr)
    {
        return false;
    }
    removeFromPosting(byDate_, dateKey(record->startTime()), record);
    removeFromPosting(byFilm_, record->filmId(), record);
    removeFromPosting(byRoom_, record->auditoriumId(), record);
    return Repository<Screening, IScreeningRepository>::erase(id);
}

void ScreeningRepository::replaceWith(ScreeningRepository& replacement) noexcept
{
    if (this == &replacement)
    {
        return;
    }
    Repository<Screening, IScreeningRepository>::replaceWith(replacement);
    byDate_.swap(replacement.byDate_);
    byFilm_.swap(replacement.byFilm_);
    byRoom_.swap(replacement.byRoom_);
}

void ScreeningRepository::filter(const std::string& date, EntityId filmId, EntityId roomId,
                                 LinkedList<const Screening*>& result) const
{
    validateFilters(date, filmId, roomId);
    if (date.empty() && filmId == 0 && roomId == 0)
    {
        list(result);
        return;
    }

    const Posting* datePosting = date.empty() ? nullptr : byDate_.find(dateKey(date));
    const Posting* filmPosting = filmId == 0 ? nullptr : byFilm_.find(filmId);
    const Posting* roomPosting = roomId == 0 ? nullptr : byRoom_.find(roomId);
    if ((!date.empty() && datePosting == nullptr)
        || (filmId != 0 && filmPosting == nullptr)
        || (roomId != 0 && roomPosting == nullptr))
    {
        LinkedList<const Screening*> empty;
        result.swap(empty);
        return;
    }
    const Posting* smallest = nullptr;
    const Posting* postings[] = {datePosting, filmPosting, roomPosting};
    for (const Posting* posting : postings)
    {
        if (posting != nullptr && (smallest == nullptr || posting->size() < smallest->size()))
        {
            smallest = posting;
        }
    }

    LinkedList<const Screening*> found;
    for (const Screening* record : *smallest)
    {
        if (matches(*record, date, filmId, roomId))
        {
            found.pushBack(record);
        }
    }
    result.swap(found);
}

void ScreeningRepository::filterSequential(const std::string& date, EntityId filmId, EntityId roomId,
                                           LinkedList<const Screening*>& result) const
{
    validateFilters(date, filmId, roomId);
    if (date.empty() && filmId == 0 && roomId == 0)
    {
        list(result);
        return;
    }
    LinkedList<const Screening*> records;
    LinkedList<const Screening*> found;
    list(records);
    for (const Screening* record : records)
    {
        if (matches(*record, date, filmId, roomId))
        {
            found.pushBack(record);
        }
    }
    result.swap(found);
}

bool ScreeningRepository::writeIndexed(const Screening& value, bool updating)
{
    const Screening* previous = findById(value.id());
    const EntityId oldDate = previous ? dateKey(previous->startTime()) : 0;
    const EntityId oldFilm = previous ? previous->filmId() : 0;
    const EntityId oldRoom = previous ? previous->auditoriumId() : 0;
    const EntityId newDate = dateKey(value.startTime());
    const EntityId newFilm = value.filmId();
    const EntityId newRoom = value.auditoriumId();
    try
    {
        // Reserve every changed posting before modifying the stored screening.
        if (oldDate != newDate)
        {
            reservePosting(byDate_, newDate);
        }
        if (oldFilm != newFilm)
        {
            reservePosting(byFilm_, newFilm);
        }
        if (oldRoom != newRoom)
        {
            reservePosting(byRoom_, newRoom);
        }

        bool saved;
        if (updating)
        {
            saved = Repository<Screening, IScreeningRepository>::update(value.id(), value);
        }
        else
        {
            saved = Repository<Screening, IScreeningRepository>::insert(value);
        }
        if (!saved)
        {
            throw std::logic_error("Screening changed during index preparation");
        }
    }
    catch (...)
    {
        discardEmptyPosting(byDate_, newDate);
        discardEmptyPosting(byFilm_, newFilm);
        discardEmptyPosting(byRoom_, newRoom);
        throw;
    }
    const Screening* stored = findById(value.id());
    commitPosting(byDate_, oldDate, newDate, stored);
    commitPosting(byFilm_, oldFilm, newFilm, stored);
    commitPosting(byRoom_, oldRoom, newRoom, stored);
    return true;
}
