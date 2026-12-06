#include "swan/runtime.h"

#include <atomic>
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

} // namespace

extern "C" void* __swan_allocate(std::uint64_t requestedSize, void (*destroy)(void*)) {
    if (requestedSize > std::numeric_limits<std::size_t>::max()) return nullptr;
    const std::size_t size = static_cast<std::size_t>(requestedSize);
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
    __swan_release(object);
}
