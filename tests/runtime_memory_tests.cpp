#include "swan/runtime.h"

#include <cstdint>
#include <cassert>
#include <cstddef>

namespace {
int destroyed = 0;

void destroyObject(void* object) {
    assert(object != nullptr);
    ++destroyed;
}
}

int main() {
    void* object = __swan_allocate(sizeof(std::size_t), destroyObject);
    assert(object != nullptr);
    assert(*static_cast<std::size_t*>(object) == 0);

    __swan_retain(object);
    __swan_release(object);
    assert(destroyed == 0);

    __swan_release(object);
    assert(destroyed == 1);

    void* second = __swan_allocate(16, destroyObject);
    assert(second != nullptr);
    __swan_destroy(second);
    assert(destroyed == 2);

    int stackValue = 0;
    __swan_retain(&stackValue);
    __swan_release(&stackValue);
    __swan_destroy(&stackValue);
    __swan_release(nullptr);
    __swan_retain(nullptr);
    assert(destroyed == 2);

    void* array = __swan_array_new(3, sizeof(int), nullptr, nullptr);
    assert(array != nullptr);
    const int first = 11;
    const int secondValue = 22;
    const int third = 33;
    __swan_array_set(array, 0, &first);
    __swan_array_set(array, 1, &secondValue);
    __swan_array_set(array, 2, &third);
    assert(__swan_array_length(array) == 3);
    int readValue = 0;
    __swan_array_get(array, 1, &readValue);
    assert(readValue == secondValue);

    void* iterator = __swan_iterator_begin(array);
    assert(iterator != nullptr);
    __swan_release(array);
    assert(__swan_iterator_has_next(iterator));
    __swan_iterator_next(iterator, &readValue);
    assert(readValue == first);
    __swan_iterator_next(iterator, &readValue);
    assert(readValue == secondValue);
    __swan_iterator_next(iterator, &readValue);
    assert(readValue == third);
    assert(!__swan_iterator_has_next(iterator));
    __swan_release(iterator);

    void* element = __swan_allocate(sizeof(int), destroyObject);
    assert(element != nullptr);
    void* pointerArray = __swan_array_new(
        1, sizeof(void*), __swan_retain, __swan_release
    );
    assert(pointerArray != nullptr);
    __swan_array_set(pointerArray, 0, &element);
    __swan_release(element);
    assert(destroyed == 2);
    void* borrowedElement = nullptr;
    __swan_array_get(pointerArray, 0, &borrowedElement);
    assert(borrowedElement != nullptr);
    __swan_release(borrowedElement);
    assert(destroyed == 2);
    __swan_release(pointerArray);
    assert(destroyed == 3);

    int taskValue = 73;
    void* task = __swan_task_new(&taskValue, sizeof(taskValue), nullptr, nullptr);
    assert(task != nullptr);
    int awaitedValue = 0;
    __swan_task_get(task, &awaitedValue, sizeof(awaitedValue));
    assert(awaitedValue == taskValue);
    __swan_release(task);

    void* emptyTask = __swan_task_new(nullptr, 0, nullptr, nullptr);
    assert(emptyTask != nullptr);
    __swan_task_get(emptyTask, nullptr, 0);
    __swan_release(emptyTask);

    const std::uint64_t enumPayload[] = {19};
    const std::uint8_t enumManaged[] = {0};
    void* enumValue = __swan_enum_new(2, 1, enumPayload, enumManaged);
    assert(enumValue != nullptr);
    assert(__swan_enum_tag(enumValue) == 2);
    void* sameTagPattern = __swan_enum_new(2, 0, nullptr, nullptr);
    assert(sameTagPattern != nullptr);
    assert(__swan_enum_equal(enumValue, sameTagPattern));
    assert(__swan_enum_equal(sameTagPattern, enumValue));
    void* differentTagPattern = __swan_enum_new(1, 0, nullptr, nullptr);
    assert(differentTagPattern != nullptr);
    assert(!__swan_enum_equal(enumValue, differentTagPattern));
    __swan_release(differentTagPattern);
    __swan_release(sameTagPattern);
    __swan_release(enumValue);

    void* enumOwnedPayload = __swan_allocate(sizeof(int), destroyObject);
    const std::uint64_t managedEnumPayload[] = {
        static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(enumOwnedPayload))
    };
    const std::uint8_t managedEnumMask[] = {1};
    void* managedEnum = __swan_enum_new(1, 1, managedEnumPayload, managedEnumMask);
    assert(managedEnum != nullptr);
    __swan_release(enumOwnedPayload);
    assert(destroyed == 3);
    __swan_release(managedEnum);
    assert(destroyed == 4);

    void* ownedTaskValue = __swan_allocate(sizeof(int), destroyObject);
    assert(ownedTaskValue != nullptr);
    void* managedTask = __swan_task_new(
        &ownedTaskValue, sizeof(ownedTaskValue), __swan_retain, __swan_release
    );
    assert(managedTask != nullptr);
    __swan_release(ownedTaskValue);
    void* awaitedTaskValue = nullptr;
    __swan_task_get(managedTask, &awaitedTaskValue, sizeof(awaitedTaskValue));
    assert(awaitedTaskValue != nullptr);
    __swan_release(awaitedTaskValue);
    __swan_release(managedTask);
    assert(destroyed == 5);

    char* joined = __swan_string_concat("swan", "lang");
    assert(joined != nullptr);
    assert(__swan_string_length(joined) == 8);
    assert(__swan_string_compare(joined, "swanlang") == 0);
    assert(__swan_string_compare(joined, "swan") > 0);
    __swan_release(joined);

    return 0;
}
