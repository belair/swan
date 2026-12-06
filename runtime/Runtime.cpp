#include "swan/runtime.h"

#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>

namespace {

struct SwanArray {
    std::size_t length;
    std::size_t elementSize;
    void* elements;
    void (*retain)(void*);
    void (*release)(void*);
};

struct SwanIterator {
    SwanArray* array;
    std::size_t index;
};

void destroyArray(void* object) {
    auto* array = static_cast<SwanArray*>(object);
    if (array->release && array->elementSize == sizeof(void*)) {
        auto** values = static_cast<void**>(array->elements);
        for (std::size_t index = 0; index < array->length; ++index)
            if (values[index]) array->release(values[index]);
    }
    std::free(array->elements);
    array->elements = nullptr;
}

void destroyIterator(void* object) {
    auto* iterator = static_cast<SwanIterator*>(object);
    if (iterator->array) __swan_release(iterator->array);
    iterator->array = nullptr;
}

SwanArray* checkedArray(void* object) {
    if (!object) std::abort();
    return static_cast<SwanArray*>(object);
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

extern "C" void* __swan_alloc(std::uint64_t size) noexcept {
    if (size > static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max()))
        return nullptr;
    return __swan_allocate(static_cast<std::size_t>(size), nullptr);
}

extern "C" void* __swan_array_new(std::uint64_t count, std::uint64_t elementSize,
                                      void (*retain)(void*), void (*release)(void*)) {
    if (count > static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max()) ||
        elementSize > static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max()))
        return nullptr;
    const auto length = static_cast<std::size_t>(count);
    const auto stride = static_cast<std::size_t>(elementSize);
    if (stride && length > std::numeric_limits<std::size_t>::max() / stride)
        return nullptr;

    auto* array = static_cast<SwanArray*>(
        __swan_allocate(sizeof(SwanArray), destroyArray)
    );
    if (!array) return nullptr;
    array->length = length;
    array->elementSize = stride;
    array->retain = retain;
    array->release = release;
    array->elements = std::calloc(length ? length : 1, stride ? stride : 1);
    if (!array->elements) {
        __swan_release(array);
        return nullptr;
    }
    return array;
}

extern "C" void __swan_array_set(void* object, std::uint64_t index, const void* value) {
    auto* array = checkedArray(object);
    if (!value || index >= array->length || !array->elementSize) std::abort();
    auto* slot = static_cast<unsigned char*>(array->elements) +
        static_cast<std::size_t>(index) * array->elementSize;
    if (array->release && array->elementSize == sizeof(void*)) {
        void* previous = nullptr;
        std::memcpy(&previous, slot, sizeof(void*));
        if (previous) array->release(previous);
    }
    std::memcpy(slot, value, array->elementSize);
    if (array->retain && array->elementSize == sizeof(void*)) {
        void* next = nullptr;
        std::memcpy(&next, slot, sizeof(void*));
        if (next) array->retain(next);
    }
}

extern "C" void __swan_array_get(void* object, std::uint64_t index, void* output) {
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

extern "C" std::uint64_t __swan_array_length(void* object) {
    return static_cast<std::uint64_t>(checkedArray(object)->length);
}

extern "C" void* __swan_iterator_begin(void* object) {
    auto* array = checkedArray(object);
    __swan_retain(array);
    auto* iterator = static_cast<SwanIterator*>(
        __swan_allocate(sizeof(SwanIterator), destroyIterator)
    );
    if (!iterator) {
        __swan_release(array);
        return nullptr;
    }
    iterator->array = array;
    iterator->index = 0;
    return iterator;
}

extern "C" int __swan_iterator_has_next(void* object) {
    if (!object) return 0;
    const auto* iterator = static_cast<const SwanIterator*>(object);
    return iterator->array && iterator->index < iterator->array->length;
}

extern "C" void __swan_iterator_next(void* object, void* output) {
    if (!__swan_iterator_has_next(object) || !output) std::abort();
    auto* iterator = static_cast<SwanIterator*>(object);
    __swan_array_get(iterator->array, iterator->index++, output);
}
