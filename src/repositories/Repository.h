#pragma once

#include "shared/data_structures/HashTable.h"
#include "shared/data_structures/LinkedList.h"
#include "entities/EntityId.h"
#include "shared/helpers/FieldValidation.h"
#include "repositories/IRepository.h"

#include <cstddef>
#include <limits>
#include <stdexcept>
#include <type_traits>
#include <utility>

// ponytail: inherited storage; inject it only when its implementation must be selected separately.
template <typename T, typename Contract = IRepository<T>>
class Repository : public Contract
{
public:
    using value_type = T;

    Repository() = default;
    ~Repository() override = default;
    Repository(const Repository&) = delete;
    Repository& operator=(const Repository&) = delete;
    Repository(Repository&&) = delete;
    Repository& operator=(Repository&&) = delete;

    std::size_t size() const noexcept override;
    bool isDirty() const noexcept override;
    void markSaved() noexcept override;
    EntityId highestId() const noexcept override;
    void markReplaced(EntityId previousHighestId) noexcept override;

    EntityId nextId() const override;
    const T* findById(EntityId id) const noexcept override;
    bool insert(const T& value) override;
    bool update(EntityId id, const T& value) override;
    bool erase(EntityId id) noexcept override;
    void list(LinkedList<const T*>& result) const override;

    typename LinkedList<T>::ConstIterator begin() const;
    typename LinkedList<T>::ConstIterator end() const;
    void replaceWith(Repository& replacement) noexcept;

protected:
    // Internal relinking only; ordinary edits use update() to keep indexes/dirty in sync.
    T* findMutableById(EntityId id);

private:
    LinkedList<T> records_;
    HashTable<EntityId, T*> index_;
    EntityId highestId_ = 0;
    bool dirty_ = false;
};

template <typename T, typename Contract>
std::size_t Repository<T, Contract>::size() const noexcept
{
    return records_.size();
}

template <typename T, typename Contract>
bool Repository<T, Contract>::isDirty() const noexcept
{
    return dirty_;
}

template <typename T, typename Contract>
void Repository<T, Contract>::markSaved() noexcept
{
    dirty_ = false;
}

template <typename T, typename Contract>
EntityId Repository<T, Contract>::highestId() const noexcept
{
    return highestId_;
}

template <typename T, typename Contract>
void Repository<T, Contract>::markReplaced(EntityId previousHighestId) noexcept
{
    if (highestId_ < previousHighestId)
    {
        highestId_ = previousHighestId;
    }
    dirty_ = true;
}

template <typename T, typename Contract>
EntityId Repository<T, Contract>::nextId() const
{
    if (highestId_ == std::numeric_limits<EntityId>::max())
    {
        throw std::overflow_error("Entity ID exhausted");
    }
    return highestId_ + 1;
}

template <typename T, typename Contract>
const T* Repository<T, Contract>::findById(EntityId id) const noexcept
{
    // The hash table stores T*, so find() returns the address of that pointer.
    T* const* indexed = index_.find(id);
    if (indexed == nullptr)
    {
        return nullptr;
    }
    return *indexed;
}

template <typename T, typename Contract>
bool Repository<T, Contract>::insert(const T& value)
{
    const EntityId id = value.id();
    field_validation::requirePositiveNumber(id, "Entity ID");
    if (index_.find(id) != nullptr)
    {
        return false;
    }

    T& record = records_.pushBack(value);
    try
    {
        if (!index_.insert(id, &record))
        {
            records_.erase(&record);
            return false;
        }
    }
    catch (...)
    {
        // Undo the list insertion if the index cannot be updated.
        records_.erase(&record);
        throw;
    }

    if (id > highestId_)
    {
        highestId_ = id;
    }
    dirty_ = true;
    return true;
}

template <typename T, typename Contract>
bool Repository<T, Contract>::update(EntityId id, const T& value)
{
    static_assert(std::is_nothrow_swappable_v<T>, "Repository update requires noexcept swap");
    if (id != value.id())
    {
        throw std::invalid_argument("Cannot change an entity ID");
    }
    T* record = findMutableById(id);
    if (record == nullptr)
    {
        return false;
    }

    // Copy first: a failed copy leaves the stored object unchanged.
    T replacement(value);
    using std::swap;
    swap(*record, replacement);
    dirty_ = true;
    return true;
}

template <typename T, typename Contract>
bool Repository<T, Contract>::erase(EntityId id) noexcept
{
    const T* record = findById(id);
    if (record == nullptr)
    {
        return false;
    }

    index_.erase(id);
    records_.erase(record);
    dirty_ = true;
    return true;
}

template <typename T, typename Contract>
void Repository<T, Contract>::list(LinkedList<const T*>& result) const
{
    LinkedList<const T*> matches;
    for (const T& record : records_)
    {
        matches.pushBack(&record);
    }
    result.swap(matches);
}

template <typename T, typename Contract>
typename LinkedList<T>::ConstIterator Repository<T, Contract>::begin() const
{
    return records_.begin();
}

template <typename T, typename Contract>
typename LinkedList<T>::ConstIterator Repository<T, Contract>::end() const
{
    return records_.end();
}

template <typename T, typename Contract>
void Repository<T, Contract>::replaceWith(Repository& replacement) noexcept
{
    if (this == &replacement)
    {
        return;
    }

    // Move the list and its index together so every pointer stays valid.
    const EntityId previousHighest = highestId_;
    records_.swap(replacement.records_);
    index_.swap(replacement.index_);
    std::swap(highestId_, replacement.highestId_);
    std::swap(dirty_, replacement.dirty_);
    markReplaced(previousHighest);
}

template <typename T, typename Contract>
T* Repository<T, Contract>::findMutableById(EntityId id)
{
    T** indexed = index_.find(id);
    return indexed == nullptr ? nullptr : *indexed;
}
