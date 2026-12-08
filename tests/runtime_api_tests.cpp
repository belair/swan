#include "swan/runtime.h"

#include <cassert>
#include <cstdint>
#include <cstring>

namespace {
int destroyed = 0;
void destroy(void*) { ++destroyed; }
void retain(void* value) { __swan_retain(value); }
void release(void* value) { __swan_release(value); }
}

int main() {
    const auto firstClockReading = __swan_monotonic_time_ns();
    const auto secondClockReading = __swan_monotonic_time_ns();
    assert(secondClockReading >= firstClockReading);

    // Enum payload ownership must retain managed values and release them once.
    void* owned = __swan_allocate(8, destroy);
    assert(owned);
    const std::uint64_t payload[] = {
        static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(owned))
    };
    const std::uint8_t managed[] = {1};
    void* value = __swan_enum_new(7, 1, payload, managed);
    assert(value);
    assert(__swan_enum_tag(value) == 7);
    assert(__swan_enum_equal(value, value) == 1);
    __swan_release(owned);
    assert(destroyed == 0);
    __swan_release(value);
    assert(destroyed == 1);
    assert(__swan_enum_new(UINT64_MAX, 0, nullptr, nullptr) == nullptr);
    assert(__swan_enum_new(0, 1, nullptr, managed) == nullptr);

    // Arrays retain values on insertion and retrieval and release stored values.
    void* array = __swan_array_new(2, sizeof(void*), retain, release);
    assert(array);
    void* item = __swan_allocate(4, destroy);
    assert(item);
    __swan_array_set(array, 0, &item);
    assert(__swan_array_length(array) == 2);
    void* copied = nullptr;
    __swan_array_get(array, 0, &copied);
    assert(copied == item);
    __swan_release(copied);
    __swan_release(item);
    assert(destroyed == 1);
    void* iterator = __swan_iterator_begin(array);
    assert(iterator && __swan_iterator_has_next(iterator));
    copied = nullptr;
    __swan_iterator_next(iterator, &copied);
    assert(copied != nullptr);
    __swan_release(copied);
    __swan_release(iterator);
    __swan_release(array);
    assert(destroyed == 2);

    // Primitive arrays use one contiguous managed allocation. Their element
    // addresses remain naturally aligned and destruction must not free the
    // interior data pointer separately.
    void* numbers = __swan_array_new(4, sizeof(std::int64_t), nullptr, nullptr);
    assert(numbers);
    for (std::uint64_t index = 0; index < 4; ++index) {
        auto* element = static_cast<std::int64_t*>(
            __swan_array_element_ptr(numbers, index)
        );
        *element = static_cast<std::int64_t>(index * 11);
    }
    for (std::uint64_t index = 0; index < 4; ++index) {
        const auto* element = static_cast<const std::int64_t*>(
            __swan_array_element_ptr(numbers, index)
        );
        assert(*element == static_cast<std::int64_t>(index * 11));
    }
    __swan_release(numbers);

    // Task result ownership is balanced across creation, retrieval and release.
    void* taskValue = __swan_allocate(4, destroy);
    assert(taskValue);
    void* result = taskValue;
    void* task = __swan_task_new(&result, sizeof(result), retain, release);
    assert(task);
    __swan_release(taskValue);
    void* taskResult = nullptr;
    __swan_task_get(task, &taskResult, sizeof(taskResult));
    assert(taskResult != nullptr);
    __swan_release(taskResult);
    __swan_release(task);
    assert(destroyed == 3);

    char* joined = __swan_string_concat("swan", " runtime");
    assert(joined && std::strcmp(joined, "swan runtime") == 0);
    assert(__swan_string_length(joined) == 12);
    assert(__swan_string_compare(joined, "swan runtime") == 0);
    __swan_release(joined);
    assert(__swan_string_compare(nullptr, "") == 0);
    assert(__swan_string_length(nullptr) == 0);

    SwanMemoryStats stats{};
    __swan_memory_stats(&stats);
    assert(stats.live_objects == 0);
    assert(stats.live_bytes == 0);
    return 0;
}
