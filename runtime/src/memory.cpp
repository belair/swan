#include "swan/runtime.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <mutex>
#include <new>
#include <thread>
#include <unordered_map>

namespace {

struct alignas(std::max_align_t) ObjectHeader {
    std::atomic<std::size_t> references{1};
    std::size_t size{0};
    void (*destroy)(void*){nullptr};
};

// A small C++-runtime-independent lock. The generated Swan executable links
// this runtime as a static archive; using pthread-backed shared_mutex here
// exposed an initialization-order failure in that link path. atomic_flag has
// a valid constant initializer and remains safe for concurrent registry access.
class RegistryMutex {
public:
    RegistryMutex() noexcept : flag_(ATOMIC_FLAG_INIT) {}
    RegistryMutex(const RegistryMutex&) = delete;
    RegistryMutex& operator=(const RegistryMutex&) = delete;

    void lock() noexcept {
        while (flag_.test_and_set(std::memory_order_acquire))
            std::this_thread::yield();
    }

    void unlock() noexcept {
        flag_.clear(std::memory_order_release);
    }

private:
    std::atomic_flag flag_;
};

struct AllocationShard {
    RegistryMutex mutex;
    std::unordered_map<void*, ObjectHeader*> entries;
};

// Sharding keeps unrelated objects from contending on one global registry
// lock while retaining safe validation of every externally supplied pointer.
constexpr std::size_t AllocationShardCount = 64;
std::array<AllocationShard, AllocationShardCount>& allocationShards() {
    // Initialize synchronization primitives on first runtime use. This avoids
    // depending on cross-translation-unit/global constructor ordering in
    // executables emitted and linked by the Swan compiler.
    static std::array<AllocationShard, AllocationShardCount> shards{};
    return shards;
}

AllocationShard& allocationShard(void* object) noexcept {
    const auto hash = std::hash<void*>{}(object);
    return allocationShards()[hash % AllocationShardCount];
}
std::atomic<std::uint64_t> liveBytes{0};
std::atomic<std::uint64_t> liveObjects{0};
std::atomic<std::uint64_t> peakBytes{0};
std::atomic<std::uint64_t> peakObjects{0};
std::atomic<std::uint64_t> allocationFailures{0};
std::atomic<std::uint64_t> invalidReferenceOperations{0};
std::atomic<std::uint64_t> referenceOverflows{0};

void updatePeak(std::atomic<std::uint64_t>& peak, std::uint64_t value) {
    auto observed = peak.load(std::memory_order_relaxed);
    while (observed < value &&
           !peak.compare_exchange_weak(observed, value,
                                       std::memory_order_relaxed,
                                       std::memory_order_relaxed)) {}
}

} // namespace

extern "C" void* __swan_allocate(std::uint64_t requestedSize, void (*destroy)(void*)) {
    if (requestedSize > std::numeric_limits<std::size_t>::max() ||
        requestedSize > std::numeric_limits<std::size_t>::max() - sizeof(ObjectHeader)) {
        allocationFailures.fetch_add(1, std::memory_order_relaxed);
        return nullptr;
    }
    const auto size = static_cast<std::size_t>(requestedSize);
    void* allocation = std::malloc(sizeof(ObjectHeader) + size);
    if (!allocation) {
        allocationFailures.fetch_add(1, std::memory_order_relaxed);
        return nullptr;
    }

    auto* header = new (allocation) ObjectHeader{};
    header->size = size;
    header->destroy = destroy;
    void* payload = static_cast<void*>(header + 1);
    if (size) std::memset(payload, 0, size);

    auto& shard = allocationShard(payload);
    try {
        std::lock_guard<RegistryMutex> lock(shard.mutex);
        const auto inserted = shard.entries.emplace(payload, header).second;
        if (!inserted) {
            header->~ObjectHeader();
            std::free(allocation);
            allocationFailures.fetch_add(1, std::memory_order_relaxed);
            return nullptr;
        }
    } catch (...) {
        header->~ObjectHeader();
        std::free(allocation);
        allocationFailures.fetch_add(1, std::memory_order_relaxed);
        return nullptr;
    }

    const auto bytes = liveBytes.fetch_add(size, std::memory_order_relaxed) + size;
    const auto objects = liveObjects.fetch_add(1, std::memory_order_relaxed) + 1;
    updatePeak(peakBytes, bytes);
    updatePeak(peakObjects, objects);
    return payload;
}

extern "C" void __swan_retain(void* object) {
    if (!object) return;
    auto& shard = allocationShard(object);
    std::lock_guard<RegistryMutex> lock(shard.mutex);
    const auto found = shard.entries.find(object);
    if (found == shard.entries.end()) {
        invalidReferenceOperations.fetch_add(1, std::memory_order_relaxed);
        return;
    }

    auto& references = found->second->references;
    auto count = references.load(std::memory_order_relaxed);
    for (;;) {
        // A zero count is the terminal state of an object whose final release
        // won the race. Never resurrect it while it is awaiting registry removal.
        if (count == 0) {
            invalidReferenceOperations.fetch_add(1, std::memory_order_relaxed);
            return;
        }
        if (count == std::numeric_limits<std::size_t>::max()) {
            referenceOverflows.fetch_add(1, std::memory_order_relaxed);
            return;
        }
        if (references.compare_exchange_weak(count, count + 1,
                                             std::memory_order_relaxed,
                                             std::memory_order_relaxed))
            return;
    }
}

extern "C" void __swan_release(void* object) {
    if (!object) return;
    ObjectHeader* header = nullptr;
    bool finalRelease = false;
    {
        // The shared lookup path is sufficient: the atomic count arbitrates
        // concurrent owners. Exclusive locking is reserved for final removal.
        auto& shard = allocationShard(object);
        std::shared_lock<std::shared_mutex> lock(shard.mutex);
        const auto found = shard.entries.find(object);
        if (found == shard.entries.end()) {
            invalidReferenceOperations.fetch_add(1, std::memory_order_relaxed);
            return;
        }
        header = found->second;
        auto count = header->references.load(std::memory_order_relaxed);
        for (;;) {
            // Saturation is deliberately permanent: decrementing a saturated
            // count could eventually free an object with outstanding owners.
            if (count == std::numeric_limits<std::size_t>::max()) return;
            if (count == 0) {
                invalidReferenceOperations.fetch_add(1, std::memory_order_relaxed);
                return;
            }
            if (header->references.compare_exchange_weak(
                    count, count - 1, std::memory_order_acq_rel,
                    std::memory_order_relaxed)) {
                finalRelease = count == 1;
                break;
            }
        }
    }
    if (!finalRelease) return;

    {
        auto& shard = allocationShard(object);
        std::unique_lock<std::shared_mutex> lock(shard.mutex);
        const auto found = shard.entries.find(object);
        if (found == shard.entries.end() || found->second != header) return;
        // The zero reference count prevents new retains/releases from touching
        // the payload while it waits for this exclusive shard removal.
        shard.entries.erase(found);
    }

    liveBytes.fetch_sub(header->size, std::memory_order_relaxed);
    liveObjects.fetch_sub(1, std::memory_order_relaxed);
    if (header->destroy) header->destroy(object);
    header->~ObjectHeader();
    std::free(header);
}

extern "C" void __swan_memory_stats(SwanMemoryStats* output) {
    if (!output) return;
    output->live_bytes = liveBytes.load(std::memory_order_relaxed);
    output->live_objects = liveObjects.load(std::memory_order_relaxed);
    output->peak_bytes = peakBytes.load(std::memory_order_relaxed);
    output->peak_objects = peakObjects.load(std::memory_order_relaxed);
    output->allocation_failures = allocationFailures.load(std::memory_order_relaxed);
    output->invalid_reference_operations =
        invalidReferenceOperations.load(std::memory_order_relaxed);
    output->reference_overflows = referenceOverflows.load(std::memory_order_relaxed);
}

extern "C" void __swan_memory_stats_reset_peak(void) {
    peakBytes.store(liveBytes.load(std::memory_order_relaxed), std::memory_order_relaxed);
    peakObjects.store(liveObjects.load(std::memory_order_relaxed), std::memory_order_relaxed);
}

extern "C" void __swan_destroy(void* object) {
    __swan_release(object);
}
