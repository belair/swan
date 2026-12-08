#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
#define SWAN_NORETURN [[noreturn]]
extern "C" {
#else
#define SWAN_NORETURN _Noreturn
#endif

typedef struct SwanMemoryStats {
    uint64_t live_bytes;
    uint64_t live_objects;
    uint64_t peak_bytes;
    uint64_t peak_objects;
    uint64_t allocation_failures;
    uint64_t invalid_reference_operations;
    uint64_t reference_overflows;
} SwanMemoryStats;

void __swan_memory_stats(SwanMemoryStats* output);
void __swan_memory_stats_reset_peak(void);
uint64_t __swan_monotonic_time_ns(void);

void* __swan_allocate(uint64_t size, void (*destroy)(void*));
void __swan_retain(void* object);
void __swan_release(void* object);
void __swan_destroy(void* object);
void* __swan_enum_new(uint64_t tag, uint64_t payload_count,
                       const uint64_t* payload, const uint8_t* managed);
uint32_t __swan_enum_tag(void* value);
int __swan_enum_equal(void* left, void* right);
void* __swan_task_new(const void* result, uint64_t result_size,
                      void (*retain)(void*), void (*release)(void*));
void __swan_task_get(void* task, void* output, uint64_t result_size);
void __swan_print(const char* value);
void __swan_log(const char* value);
SWAN_NORETURN void __swan_panic(const char* message);
char* __swan_string_concat(const char* left, const char* right);
int __swan_string_compare(const char* left, const char* right);
uint64_t __swan_string_length(const char* value);

#ifdef __cplusplus
void* __swan_array_new(uint64_t count, uint64_t element_size,
                       void (*retain)(void*) = nullptr,
                       void (*release)(void*) = nullptr);
#else
void* __swan_array_new(uint64_t count, uint64_t element_size,
                       void (*retain)(void*), void (*release)(void*));
#endif
void* __swan_array_element_ptr(void* array, uint64_t index);
void __swan_array_set(void* array, uint64_t index, const void* value);
void __swan_array_get(void* array, uint64_t index, void* output);
uint64_t __swan_array_length(void* array);

void* __swan_iterator_begin(void* array);
int __swan_iterator_has_next(void* iterator);
void __swan_iterator_next(void* iterator, void* output);

#ifdef __cplusplus
}
#endif
#undef SWAN_NORETURN
