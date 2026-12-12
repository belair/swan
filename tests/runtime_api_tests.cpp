#include "argon/runtime.h"

#include <cassert>
#include <cstdint>
#include <cstring>

namespace {
int destroyed = 0;
void destroy(void*) { ++destroyed; }
void retain(void* value) { __argon_retain(value); }
void release(void* value) { __argon_release(value); }
}

int main() {
    const auto firstClockReading = __argon_monotonic_time_ns();
    const auto secondClockReading = __argon_monotonic_time_ns();
    assert(secondClockReading >= firstClockReading);

    // Enum payload ownership must retain managed values and release them once.
    void* owned = __argon_allocate(8, destroy);
    assert(owned);
    const std::uint64_t payload[] = {
        static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(owned))
    };
    const std::uint8_t managed[] = {1};
    void* value = __argon_enum_new(7, 1, payload, managed);
    assert(value);
    assert(__argon_enum_tag(value) == 7);
    assert(__argon_enum_equal(value, value) == 1);
    __argon_release(owned);
    assert(destroyed == 0);
    __argon_release(value);
    assert(destroyed == 1);
    assert(__argon_enum_new(UINT64_MAX, 0, nullptr, nullptr) == nullptr);
    assert(__argon_enum_new(0, 1, nullptr, managed) == nullptr);

    // Arrays retain values on insertion and retrieval and release stored values.
    void* array = __argon_array_new(2, sizeof(void*), retain, release);
    assert(array);
    void* item = __argon_allocate(4, destroy);
    assert(item);
    __argon_array_set(array, 0, &item);
    assert(__argon_array_length(array) == 2);
    void* copied = nullptr;
    __argon_array_get(array, 0, &copied);
    assert(copied == item);
    __argon_release(copied);
    __argon_release(item);
    assert(destroyed == 1);
    void* iterator = __argon_iterator_begin(array);
    assert(iterator && __argon_iterator_has_next(iterator));
    copied = nullptr;
    __argon_iterator_next(iterator, &copied);
    assert(copied != nullptr);
    __argon_release(copied);
    __argon_release(iterator);
    __argon_release(array);
    assert(destroyed == 2);

    // Primitive arrays use one contiguous managed allocation. Their element
    // addresses remain naturally aligned and destruction must not free the
    // interior data pointer separately.
    void* numbers = __argon_array_new(4, sizeof(std::int64_t), nullptr, nullptr);
    assert(numbers);
    for (std::uint64_t index = 0; index < 4; ++index) {
        auto* element = static_cast<std::int64_t*>(
            __argon_array_element_ptr(numbers, index)
        );
        *element = static_cast<std::int64_t>(index * 11);
    }
    for (std::uint64_t index = 0; index < 4; ++index) {
        const auto* element = static_cast<const std::int64_t*>(
            __argon_array_element_ptr(numbers, index)
        );
        assert(*element == static_cast<std::int64_t>(index * 11));
    }
    __argon_release(numbers);

    // Task result ownership is balanced across creation, retrieval and release.
    void* taskValue = __argon_allocate(4, destroy);
    assert(taskValue);
    void* result = taskValue;
    void* task = __argon_task_new(&result, sizeof(result), retain, release);
    assert(task);
    __argon_release(taskValue);
    void* taskResult = nullptr;
    __argon_task_get(task, &taskResult, sizeof(taskResult));
    assert(taskResult != nullptr);
    __argon_release(taskResult);
    __argon_release(task);
    assert(destroyed == 3);

    char* joined = __argon_string_concat("argon", " runtime");
    assert(joined && std::strcmp(joined, "argon runtime") == 0);
    assert(__argon_string_length(joined) == 12);
    assert(__argon_string_compare(joined, "argon runtime") == 0);
    __argon_release(joined);
    assert(__argon_string_compare(nullptr, "") == 0);
    assert(__argon_string_length(nullptr) == 0);

    ArgonMemoryStats stats{};
    __argon_memory_stats(&stats);
    assert(stats.live_objects == 0);
    assert(stats.live_bytes == 0);
    return 0;
}
