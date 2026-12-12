#include "argon/runtime.h"

#include <cstdio>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <cstdlib>
#include <cstring>
#include <chrono>

namespace {

struct ArgonArray {
    std::size_t length;
    std::size_t elementSize;
    void* elements;
    void (*retain)(void*);
    void (*release)(void*);
};

struct ArgonIterator {
    ArgonArray* array;
    std::size_t index;
};

struct ArgonTask {
    std::size_t resultSize;
    void* result;
    void (*retain)(void*);
    void (*release)(void*);
};

struct ArgonEnum {
    std::uint32_t tag;
    std::size_t payloadCount;
    std::uint64_t* payload;
    std::uint8_t* managed;
};

void destroyArray(void* object) {
    auto* array = static_cast<ArgonArray*>(object);
    if (array->elements && array->release && array->elementSize == sizeof(void*)) {
        auto** values = static_cast<void**>(array->elements);
        for (std::size_t index = 0; index < array->length; ++index)
            if (values[index]) array->release(values[index]);
    }
    // Primitive arrays store their element buffer immediately after the
    // header in the same managed allocation. Managed-element arrays retain a
    // separate buffer because their destructor must visit each pointer slot.
    if (array->elements && array->elements != static_cast<void*>(array + 1))
        std::free(array->elements);
    array->elements = nullptr;
}

void destroyEnum(void* object) {
    auto* value = static_cast<ArgonEnum*>(object);
    // Either allocation may succeed independently. Always free both buffers,
    // including the partial-construction path when the other allocation fails.
    if (value->payload && value->managed) {
        for (std::size_t index = 0; index < value->payloadCount; ++index) {
            if (!value->managed[index]) continue;
            void* payload = reinterpret_cast<void*>(static_cast<std::uintptr_t>(value->payload[index]));
            if (payload) __argon_release(payload);
        }
    }
    std::free(value->payload);
    std::free(value->managed);
    value->payload = nullptr;
    value->managed = nullptr;
}

void destroyTask(void* object) {
    auto* task = static_cast<ArgonTask*>(object);
    if (task->result && task->release && task->resultSize == sizeof(void*)) {
        void* value = nullptr;
        std::memcpy(&value, task->result, sizeof(void*));
        if (value) task->release(value);
    }
    std::free(task->result);
    task->result = nullptr;
}

void destroyString(void* value) {
    // __argon_allocate owns the payload and frees it with the allocation header.
    (void)value;
}

void destroyIterator(void* object) {
    auto* iterator = static_cast<ArgonIterator*>(object);
    if (iterator->array) __argon_release(iterator->array);
    iterator->array = nullptr;
}

ArgonArray* checkedArray(void* object) {
    if (!object) std::abort();
    return static_cast<ArgonArray*>(object);
}

} // namespace

extern "C" void* __argon_enum_new(std::uint64_t tag, std::uint64_t payloadCount,
                                      const std::uint64_t* payload, const std::uint8_t* managed) {
    if (tag > std::numeric_limits<std::uint32_t>::max() ||
        payloadCount > static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max()) ||
        (payloadCount && (!payload || !managed)) ||
        payloadCount > std::numeric_limits<std::size_t>::max() / sizeof(std::uint64_t))
        return nullptr;
    auto* value = static_cast<ArgonEnum*>(__argon_allocate(sizeof(ArgonEnum), destroyEnum));
    if (!value) return nullptr;
    value->tag = static_cast<std::uint32_t>(tag);
    value->payloadCount = static_cast<std::size_t>(payloadCount);
    if (!value->payloadCount) return value;
    value->payload = static_cast<std::uint64_t*>(
        std::malloc(value->payloadCount * sizeof(std::uint64_t))
    );
    value->managed = static_cast<std::uint8_t*>(std::malloc(value->payloadCount));
    if (!value->payload || !value->managed) {
        __argon_release(value);
        return nullptr;
    }
    std::memcpy(value->payload, payload, value->payloadCount * sizeof(std::uint64_t));
    std::memcpy(value->managed, managed, value->payloadCount);
    for (std::size_t index = 0; index < value->payloadCount; ++index) {
        if (!value->managed[index]) continue;
        void* item = reinterpret_cast<void*>(static_cast<std::uintptr_t>(value->payload[index]));
        if (item) __argon_retain(item);
    }
    return value;
}

extern "C" std::uint32_t __argon_enum_tag(void* object) {
    if (!object) std::abort();
    return static_cast<ArgonEnum*>(object)->tag;
}

extern "C" int __argon_enum_equal(void* leftObject, void* rightObject) {
    if (leftObject == rightObject) return 1;
    if (!leftObject || !rightObject) return 0;
    const auto* left = static_cast<const ArgonEnum*>(leftObject);
    const auto* right = static_cast<const ArgonEnum*>(rightObject);
    if (left->tag != right->tag) return 0;
    // A zero-payload value is the compiler's variant-pattern sentinel.
    if (left->payloadCount == 0 || right->payloadCount == 0) return 1;
    if (left->payloadCount != right->payloadCount) return 0;
    for (std::size_t index = 0; index < left->payloadCount; ++index)
        if (left->payload[index] != right->payload[index]) return 0;
    return 1;
}

extern "C" void* __argon_task_new(const void* result, std::uint64_t resultSize,
                                      void (*retain)(void*), void (*release)(void*)) {
    if (resultSize > static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max()) ||
        (resultSize && !result)) return nullptr;
    auto* task = static_cast<ArgonTask*>(__argon_allocate(sizeof(ArgonTask), destroyTask));
    if (!task) return nullptr;
    task->resultSize = static_cast<std::size_t>(resultSize);
    task->result = std::malloc(task->resultSize ? task->resultSize : 1);
    task->retain = retain;
    task->release = release;
    if (!task->result) {
        __argon_release(task);
        return nullptr;
    }
    if (task->resultSize) std::memcpy(task->result, result, task->resultSize);
    if (task->retain && task->resultSize == sizeof(void*)) {
        void* value = nullptr;
        std::memcpy(&value, task->result, sizeof(void*));
        if (value) task->retain(value);
    }
    return task;
}

extern "C" void __argon_task_get(void* object, void* output, std::uint64_t resultSize) {
    if (!object) std::abort();
    auto* task = static_cast<ArgonTask*>(object);
    if (resultSize != task->resultSize || (resultSize && !output)) std::abort();
    if (resultSize) std::memcpy(output, task->result, task->resultSize);
    if (task->retain && task->resultSize == sizeof(void*)) {
        void* value = nullptr;
        std::memcpy(&value, output, sizeof(void*));
        if (value) task->retain(value);
    }
}

extern "C" std::uint64_t __argon_monotonic_time_ns() {
    using Clock = std::chrono::steady_clock;
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(
            Clock::now().time_since_epoch()
        ).count()
    );
}

extern "C" void __argon_print(const char* value) {
    if (value) std::fputs(value, stdout);
    std::fflush(stdout);
}

extern "C" void __argon_log(const char* value) {
    if (value) std::fputs(value, stderr);
    std::fputc('\n', stderr);
    std::fflush(stderr);
}


extern "C" void* __argon_array_new(std::uint64_t count, std::uint64_t elementSize,
                                      void (*retain)(void*), void (*release)(void*)) {
    if (count > static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max()) ||
        elementSize > static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max()))
        return nullptr;
    const auto length = static_cast<std::size_t>(count);
    const auto stride = static_cast<std::size_t>(elementSize);
    if (stride && length > std::numeric_limits<std::size_t>::max() / stride)
        return nullptr;

    const bool hasManagedElements = retain || release;
    if (!hasManagedElements) {
        const std::size_t dataBytes = length * stride;
        if (dataBytes > std::numeric_limits<std::size_t>::max() - sizeof(ArgonArray))
            return nullptr;
        // One managed allocation, one zero-fill, and one registry insertion.
        // This is the common path for numeric/bool arrays used by tight loops.
        auto* array = static_cast<ArgonArray*>(
            __argon_allocate(sizeof(ArgonArray) + dataBytes, destroyArray)
        );
        if (!array) return nullptr;
        array->length = length;
        array->elementSize = stride;
        array->elements = static_cast<void*>(array + 1);
        array->retain = nullptr;
        array->release = nullptr;
        return array;
    }

    auto* array = static_cast<ArgonArray*>(
        __argon_allocate(sizeof(ArgonArray), destroyArray)
    );
    if (!array) return nullptr;
    array->length = length;
    array->elementSize = stride;
    array->retain = retain;
    array->release = release;
    array->elements = std::calloc(length ? length : 1, stride ? stride : 1);
    if (!array->elements) {
        __argon_release(array);
        return nullptr;
    }
    return array;
}

extern "C" void* __argon_array_element_ptr(void* object, std::uint64_t index) {
    auto* array = checkedArray(object);
    if (index >= array->length || !array->elementSize) std::abort();
    return static_cast<unsigned char*>(array->elements) +
        static_cast<std::size_t>(index) * array->elementSize;
}

extern "C" void __argon_array_set(void* object, std::uint64_t index, const void* value) {
    auto* array = checkedArray(object);
    if (!value || index >= array->length || !array->elementSize) std::abort();
    auto* slot = static_cast<unsigned char*>(array->elements) +
        static_cast<std::size_t>(index) * array->elementSize;
    if (array->retain && array->release &&
        array->elementSize == sizeof(void*)) {
        void* next = nullptr;
        void* previous = nullptr;
        std::memcpy(&next, value, sizeof(void*));
        std::memcpy(&previous, slot, sizeof(void*));
        if (next) array->retain(next);
        if (previous) array->release(previous);
    }
    std::memcpy(slot, value, array->elementSize);
}

extern "C" void __argon_array_get(void* object, std::uint64_t index, void* output) {
    auto* array = checkedArray(object);
    if (!output || index >= array->length || !array->elementSize) std::abort();
    std::memcpy(output,
                static_cast<unsigned char*>(array->elements) +
                    static_cast<std::size_t>(index) * array->elementSize,
                array->elementSize);
    if (array->retain && array->elementSize == sizeof(void*)) {
        void* value = nullptr;
        std::memcpy(&value, output, sizeof(void*));
        if (value) array->retain(value);
    }
}

extern "C" std::uint64_t __argon_array_length(void* object) {
    return static_cast<std::uint64_t>(checkedArray(object)->length);
}

extern "C" void* __argon_iterator_begin(void* object) {
    auto* array = checkedArray(object);
    __argon_retain(array);
    auto* iterator = static_cast<ArgonIterator*>(
        __argon_allocate(sizeof(ArgonIterator), destroyIterator)
    );
    if (!iterator) {
        __argon_release(array);
        return nullptr;
    }
    iterator->array = array;
    iterator->index = 0;
    return iterator;
}

extern "C" int __argon_iterator_has_next(void* object) {
    if (!object) return 0;
    const auto* iterator = static_cast<const ArgonIterator*>(object);
    return iterator->array && iterator->index < iterator->array->length;
}

extern "C" void __argon_iterator_next(void* object, void* output) {
    if (!__argon_iterator_has_next(object) || !output) std::abort();
    auto* iterator = static_cast<ArgonIterator*>(object);
    __argon_array_get(iterator->array, iterator->index++, output);
}

extern "C" char* __argon_string_concat(const char* left, const char* right) {
    if (!left) left = "";
    if (!right) right = "";
    const std::size_t leftLength = std::strlen(left);
    const std::size_t rightLength = std::strlen(right);
    if (leftLength == std::numeric_limits<std::size_t>::max() ||
        rightLength > std::numeric_limits<std::size_t>::max() - leftLength - 1)
        return nullptr;
    const std::size_t length = leftLength + rightLength;
    auto* result = static_cast<char*>(
        __argon_allocate(length + 1, destroyString)
    );
    if (!result) return nullptr;
    std::memcpy(result, left, leftLength);
    std::memcpy(result + leftLength, right, rightLength);
    result[length] = '\0';
    return result;
}

extern "C" int __argon_string_compare(const char* left, const char* right) {
    if (!left) left = "";
    if (!right) right = "";
    return std::strcmp(left, right);
}

extern "C" std::uint64_t __argon_string_length(const char* value) {
    return value ? static_cast<std::uint64_t>(std::strlen(value)) : 0;
}

extern "C" void __argon_panic(const char* message) {
    __argon_log(message ? message : "Argon panic");
    std::abort();
}
