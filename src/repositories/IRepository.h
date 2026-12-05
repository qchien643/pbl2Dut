#pragma once

#include "shared/data_structures/LinkedList.h"
#include "entities/EntityId.h"

template <typename T>
class IRepository
{
public:
    virtual ~IRepository() = default;

    virtual std::size_t size() const noexcept = 0;
    bool empty() const noexcept { return size() == 0; }
    virtual bool isDirty() const noexcept = 0;
    virtual void markSaved() noexcept = 0;
    virtual EntityId highestId() const noexcept = 0;
    // Preserve the old ID watermark and mark the newly installed store unsaved.
    virtual void markReplaced(EntityId previousHighestId) noexcept = 0;

    // IDs are unique; nextId() returns an unused positive ID or throws on exhaustion.
    // Stored addresses stay valid across insert/update, until erase/replacement.
    // A failed write leaves records, ID watermark and dirty unchanged.
    // Erase does not allocate/throw and succeeds whenever the ID exists.
    virtual EntityId nextId() const = 0;
    virtual const T* findById(EntityId id) const noexcept = 0;
    virtual bool insert(const T& value) = 0;
    virtual bool update(EntityId id, const T& value) = 0;
    virtual bool erase(EntityId id) noexcept = 0;

    // Output is a snapshot of borrowed pointers, not copies of stored entities.
    // Failure leaves result unchanged. Erasing/replacing records invalidates pointers.
    virtual void list(LinkedList<const T*>& result) const = 0;
};
