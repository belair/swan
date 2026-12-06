#include "swan/runtime.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <mutex>
#include <new>
#include <unordered_map>

namespace {

struct alignas(std::max_align_t) ObjectHeader {
    std::atomic<std::size_t> references{1};
    std::size_t size{0};
    void (*destroy)(void*){nullptr};
};

std::mutex allocationsMutex;
std::unordered_map<void*, ObjectHeader*> allocations;

struct ArrayStorage {
    std::uint64_t count{0};
    std::uint64_t elementSize{0};
    void* elements{nullptr};
    void (*retain)(void*){nullptr};
    void (*release)(void*){nullptr};
};

struct IteratorStorage {
    void* array{nullptr};
    std::uint64_t index{0};
};

void destroyArray(void* object) {
    auto* array = static_cast<ArrayStorage*>(object);
    if (array->release && array->elements) {
        auto* bytes = static_cast<unsigned char*>(array->elements);
        for (std::uint64_t i = 0; i < array->count; ++i) {
            void* element = nullptr;
            std::memcpy(&element, bytes + i * array->elementSize,
                        std::min<std::size_t>(sizeof(element),
                                              static_cast<std::size_t>(array->elementSize)));
            if (element) array->release(element);
        }
    }
    std::free(array->elements);
    array->elements = nullptr;
    array->~ArrayStorage();
}

void destroyIterator(void* object) {
    auto* iterator = static_cast<IteratorStorage*>(object);
    __swan_release(iterator->array);
    iterator->array = nullptr;
    iterator->~IteratorStorage();
}

ArrayStorage* asArray(void* object) {
    if (!object) return nullptr;
    std::lock_guard<std::mutex> lock(allocationsMutex);
    auto found = allocations.find(object);
    if (found == allocations.end()) return nullptr;
    return static_cast<ArrayStorage*>(object);
}

IteratorStorage* asIterator(void* object) {
    if (!object) return nullptr;
    std::lock_guard<std::mutex> lock(allocationsMutex);
    auto found = allocations.find(object);
    if (found == allocations.end()) return nullptr;
    return static_cast<IteratorStorage*>(object);
}

} // namespace

extern "C" void* __swan_allocate(std::size_t size, void (*destroy)(void*)) {
    if (size > std::numeric_limits<std::size_t>::max() - sizeof(ObjectHeader))
        return nullptr;
    void* allocation = std::malloc(sizeof(ObjectHeader) + size);
    if (!allocation) return nullptr;
    auto* header = new (allocation) ObjectHeader{};
    header->size = size;
    header->destroy = destroy;
    void* payload = static_cast<void*>(header + 1);
    if (size) std::memset(payload, 0, size);
    try {
        std::lock_guard<std::mutex> lock(allocationsMutex);
        allocations.emplace(payload, header);
    } catch (...) {
        header->~ObjectHeader();
        std::free(allocation);
        return nullptr;
    }
    return payload;
}

extern "C" void __swan_retain(void* object) {
    if (!object) return;
    std::lock_guard<std::mutex> lock(allocationsMutex);
    auto found = allocations.find(object);
    if (found == allocations.end()) return;
    auto& references = found->second->references;
    const auto count = references.load(std::memory_order_relaxed);
    if (count != std::numeric_limits<std::size_t>::max())
        references.fetch_add(1, std::memory_order_relaxed);
}

extern "C" void __swan_release(void* object) {
    if (!object) return;
    ObjectHeader* header = nullptr;
    {
        std::lock_guard<std::mutex> lock(allocationsMutex);
        auto found = allocations.find(object);
        if (found == allocations.end()) return;
        header = found->second;
        if (header->references.fetch_sub(1, std::memory_order_acq_rel) != 1)
            return;
        allocations.erase(found);
    }
    if (header->destroy) header->destroy(object);
    header->~ObjectHeader();
    std::free(header);
}

extern "C" void __swan_destroy(void* object) {
    // Heap-managed objects share the same destruction path. Stack objects are
    // not registered here; their generated type-specific drop code runs inline.
    __swan_release(object);
}

extern "C" void* __swan_array_new(std::uint64_t count, std::uint64_t elementSize,
                                    void (*retain)(void*), void (*release)(void*)) {
    if (!elementSize || count > std::numeric_limits<std::size_t>::max() / elementSize ||
        ((retain == nullptr) != (release == nullptr)) ||
        ((retain || release) && elementSize < sizeof(void*)))
        return nullptr;
    auto* array = static_cast<ArrayStorage*>(
        __swan_allocate(sizeof(ArrayStorage), destroyArray));
    if (!array) return nullptr;
    new (array) ArrayStorage{};
    array->count = count;
    array->elementSize = elementSize;
    array->retain = retain;
    array->release = release;
    const std::size_t bytes = static_cast<std::size_t>(count * elementSize);
    if (bytes) {
        array->elements = std::calloc(1, bytes);
        if (!array->elements) {
            __swan_release(array);
            return nullptr;
        }
    }
    return array;
}

extern "C" void __swan_array_set(void* object, std::uint64_t index, const void* value) {
    auto* array = asArray(object);
    if (!array || index >= array->count || !value || !array->elements) return;
    auto* destination = static_cast<unsigned char*>(array->elements) +
                        static_cast<std::size_t>(index * array->elementSize);
    if (array->release) {
        void* previous = nullptr;
        std::memcpy(&previous, destination,
                    std::min<std::size_t>(sizeof(previous),
                                          static_cast<std::size_t>(array->elementSize)));
        if (previous) array->release(previous);
    }
    std::memcpy(destination, value, static_cast<std::size_t>(array->elementSize));
    if (array->retain) {
        void* stored = nullptr;
        std::memcpy(&stored, destination,
                    std::min<std::size_t>(sizeof(stored),
                                          static_cast<std::size_t>(array->elementSize)));
        if (stored) array->retain(stored);
    }
}

extern "C" void __swan_array_get(void* object, std::uint64_t index, void* output) {
    auto* array = asArray(object);
    if (!array || index >= array->count || !output || !array->elements) return;
    const auto* source = static_cast<const unsigned char*>(array->elements) +
                         static_cast<std::size_t>(index * array->elementSize);
    std::memcpy(output, source, static_cast<std::size_t>(array->elementSize));
    if (array->retain) {
        void* copied = nullptr;
        std::memcpy(&copied, output,
                    std::min<std::size_t>(sizeof(copied),
                                          static_cast<std::size_t>(array->elementSize)));
        if (copied) array->retain(copied);
    }
}

extern "C" std::uint64_t __swan_array_length(void* object) {
    auto* array = asArray(object);
    return array ? array->count : 0;
}

extern "C" void* __swan_iterator_begin(void* object) {
    if (!asArray(object)) return nullptr;
    auto* iterator = static_cast<IteratorStorage*>(
        __swan_allocate(sizeof(IteratorStorage), destroyIterator));
    if (!iterator) return nullptr;
    new (iterator) IteratorStorage{};
    iterator->array = object;
    iterator->index = 0;
    __swan_retain(object);
    return iterator;
}

extern "C" int __swan_iterator_has_next(void* object) {
    auto* iterator = asIterator(object);
    if (!iterator) return 0;
    auto* array = asArray(iterator->array);
    return array && iterator->index < array->count ? 1 : 0;
}

extern "C" void __swan_iterator_next(void* object, void* output) {
    auto* iterator = asIterator(object);
    if (!iterator || !output) return;
    auto* array = asArray(iterator->array);
    if (!array || iterator->index >= array->count) return;
    __swan_array_get(array, iterator->index, output);
    ++iterator->index;
}
