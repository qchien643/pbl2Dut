#include "repositories/FilmRepository.h"
#include "shared/helpers/TextNormalization.h"
#include "shared/helpers/TextSearch.h"

#include <type_traits>
#include <stdexcept>
#include <utility>

namespace {
// ponytail: fixed session budget; raise n/rebuild if distinct inserted names outgrow it.
const std::size_t expectedFilmTitles = 1000;
const double targetFalsePositiveRate = 0.01;
}

FilmRepository::FilmRepository()
    : titleBloom_(expectedFilmTitles, targetFalsePositiveRate)
{
}

bool FilmRepository::insert(const Film& value)
{
    if (findById(value.id()) != nullptr)
    {
        return false;
    }
    return writeIndexed(value, false);
}

bool FilmRepository::update(EntityId id, const Film& value)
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

bool FilmRepository::erase(EntityId id) noexcept
{
    const Film* record = findById(id);
    if (record == nullptr)
    {
        return false;
    }
    titleIndex_.erase(*record);
    return Repository<Film, IFilmRepository>::erase(id);
}

bool FilmRepository::titleExistsExact(const std::string& title, EntityId excludedId) const
{
    if (!titleBloom_.mightContain(title))
    {
        return false;
    }

    const std::vector<std::string> keys = text_search::makeTrigrams(text_normalization::normalize(title));
    if (keys.empty())
    {
        // Short words and punctuation-only titles have no trigram posting to check.
        LinkedList<const Film*> records;
        list(records);
        for (const Film* film : records)
        {
            if (film->id() != excludedId && film->title() == title)
            {
                return true;
            }
        }
        return false;
    }

    const std::vector<const Film*>* posting = titleIndex_.smallestPosting(keys);
    if (posting == nullptr)
    {
        return false;
    }
    for (const Film* film : *posting)
    {
        if (film->id() != excludedId && film->title() == title)
        {
            return true;
        }
    }
    return false;
}

void FilmRepository::searchTitle(const std::string& query,
                                LinkedList<const Film*>& result) const
{
    if (query.find_first_not_of(" \t\r\n\f\v") == std::string::npos)
    {
        list(result);
        return;
    }
    const std::vector<std::u32string> words = text_search::queryWords(text_normalization::normalize(query));
    LinkedList<const Film*> matches;
    for (const Film* film : titleIndex_.candidates(words))
    {
        if (text_search::matches(film->normalizedTitle(), words))
        {
            matches.pushBack(film);
        }
    }
    result.swap(matches);
}

void FilmRepository::searchTitleSequential(const std::string& query,
                                           LinkedList<const Film*>& result) const
{
    if (query.find_first_not_of(" \t\r\n\f\v") == std::string::npos)
    {
        list(result);
        return;
    }
    const std::vector<std::u32string> words = text_search::queryWords(text_normalization::normalize(query));
    LinkedList<const Film*> records;
    LinkedList<const Film*> matches;
    list(records);
    for (const Film* film : records)
    {
        if (text_search::matches(film->normalizedTitle(), words))
        {
            matches.pushBack(film);
        }
    }
    result.swap(matches);
}

void FilmRepository::replaceWith(FilmRepository& replacement) noexcept
{
    if (this == &replacement)
    {
        return;
    }
    Repository<Film, IFilmRepository>::replaceWith(replacement);
    titleIndex_.swap(replacement.titleIndex_);
    static_assert(std::is_nothrow_swappable_v<BloomFilter>, "Bloom commit must not throw");
    std::swap(titleBloom_, replacement.titleBloom_);
}

bool FilmRepository::writeIndexed(const Film& value, bool updating)
{
    // Set before any allocating write: rollback may leave extra bits, never missing bits.
    titleBloom_.add(value.title());
    titleIndex_.write(value, value.normalizedTitle(), [this, &value, updating]() -> const Film* {
        bool saved;
        if (updating)
        {
            saved = Repository<Film, IFilmRepository>::update(value.id(), value);
        }
        else
        {
            saved = Repository<Film, IFilmRepository>::insert(value);
        }
        if (!saved)
        {
            throw std::logic_error("Film changed during index preparation");
        }
        return findById(value.id());
    });
    return true;
}
