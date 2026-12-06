#include "swan/runtime.h"

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <thread>
#include <vector>

namespace {
std::uint64_t destroyed = 0;
void destroyObject(void*) { ++destroyed; }
}

int main() {
    SwanMemoryStats before{};
    __swan_memory_stats(&before);
    assert(before.live_objects == 0);

    void* object = __swan_allocate(sizeof(std::size_t), destroyObject);
    assert(object && *static_cast<std::size_t*>(object) == 0);
    SwanMemoryStats allocated{};
    __swan_memory_stats(&allocated);
    assert(allocated.live_objects == 1);
    assert(allocated.live_bytes >= sizeof(std::size_t));

    __swan_retain(object);
    __swan_release(object);
    assert(destroyed == 0);
    __swan_release(object);
    assert(destroyed == 1);

    void* second = __swan_allocate(16, destroyObject);
    assert(second);
    __swan_destroy(second);
    assert(destroyed == 2);

    int stackValue = 0;
    __swan_retain(&stackValue);
    __swan_release(&stackValue);
    __swan_destroy(&stackValue);
    __swan_release(nullptr);
    __swan_retain(nullptr);

    // Concurrent retains/releases exercise the runtime's shared lookup path.
    void* shared = __swan_allocate(8, destroyObject);
    assert(shared);
    constexpr int threadCount = 8;
    constexpr int iterations = 10000;
    std::vector<std::thread> workers;
    for (int t = 0; t < threadCount; ++t) {
        __swan_retain(shared);
        workers.emplace_back([shared] {
            for (int i = 0; i < iterations; ++i) {
                __swan_retain(shared);
                __swan_release(shared);
            }
            __swan_release(shared);
        });
    }
    for (auto& worker : workers) worker.join();
    __swan_release(shared);

    // Concurrent independent allocation lifetimes exercise registry sharding,
    // not only contention on one shared object's reference counter.
    workers.clear();
    constexpr int allocationsPerThread = 2500;
    for (int t = 0; t < threadCount; ++t) {
        workers.emplace_back([] {
            for (int i = 0; i < allocationsPerThread; ++i) {
                void* item = __swan_allocate(
                    static_cast<std::uint64_t>((i % 64) + 1), nullptr
                );
                assert(item);
                __swan_retain(item);
                __swan_release(item);
                __swan_release(item);
            }
        });
    }
    for (auto& worker : workers) worker.join();

    // Allocation/release churn catches leaks and runaway live-byte accounting.
    __swan_memory_stats_reset_peak();
    for (int i = 0; i < 20000; ++i) {
        void* item = __swan_allocate(static_cast<std::uint64_t>((i % 128) + 1), nullptr);
        assert(item);
        __swan_release(item);
    }
    SwanMemoryStats after{};
    __swan_memory_stats(&after);
    assert(after.live_objects == 0);
    assert(after.live_bytes == 0);
    assert(after.peak_objects >= 1);
    assert(after.peak_bytes >= 1);
    assert(after.allocation_failures == 0);
    assert(after.invalid_reference_operations >= 3);
    assert(after.reference_overflows == 0);

    // Overflow-sized allocations must fail cleanly rather than wrap.
    void* impossible = __swan_allocate(std::numeric_limits<std::uint64_t>::max(), nullptr);
    assert(impossible == nullptr);
    __swan_memory_stats(&after);
    assert(after.allocation_failures >= 1);
    assert(after.live_objects == 0);
    assert(after.live_bytes == 0);
    return 0;
}
