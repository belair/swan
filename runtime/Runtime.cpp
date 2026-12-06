#include <cstdio>
#include <cstdlib>
#include <cstddef>
#include <limits>
#include <mutex>
#include <new>
#include <unordered_map>

namespace {

struct AllocationHeader {
    std::size_t references;
    std::size_t size;
};

std::mutex allocationMutex;
std::unordered_map<void*, AllocationHeader*> allocations;

void releaseAllocation(void* object) noexcept {
    if (!object) return;
    AllocationHeader* allocation = nullptr;
    {
        std::lock_guard<std::mutex> lock(allocationMutex);
        const auto found = allocations.find(object);
        // Static strings and foreign pointers are not owned by this allocator.
        if (found == allocations.end()) return;
        allocation = found->second;
        if (allocation->references > 1) {
            --allocation->references;
            return;
        }
        allocations.erase(found);
    }
    std::free(allocation);
}

} // namespace

extern "C" void __swan_print(const char* value) {
    if (value) std::fputs(value, stdout);
    std::fflush(stdout);
}

extern "C" void __swan_log(const char* value) {
    if (value) std::fputs(value, stderr);
    std::fputc('\n', stderr);
    std::fflush(stderr);
}

extern "C" void* __swan_alloc(std::size_t size) noexcept {
    if (size > std::numeric_limits<std::size_t>::max() - sizeof(AllocationHeader))
        return nullptr;
    auto* allocation = static_cast<AllocationHeader*>(
        std::malloc(sizeof(AllocationHeader) + (size ? size : 1))
    );
    if (!allocation) return nullptr;
    allocation->references = 1;
    allocation->size = size;
    void* object = allocation + 1;
    try {
        std::lock_guard<std::mutex> lock(allocationMutex);
        allocations.emplace(object, allocation);
    } catch (...) {
        std::free(allocation);
        return nullptr;
    }
    return object;
}

extern "C" void __swan_retain(void* object) noexcept {
    if (!object) return;
    std::lock_guard<std::mutex> lock(allocationMutex);
    const auto found = allocations.find(object);
    if (found != allocations.end() &&
        found->second->references != std::numeric_limits<std::size_t>::max())
        ++found->second->references;
}

extern "C" void __swan_release(void* object) noexcept {
    releaseAllocation(object);
}

extern "C" void __swan_destroy(void* object) noexcept {
    releaseAllocation(object);
}
