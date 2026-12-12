#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
#define ARGON_NORETURN [[noreturn]]
extern "C" {
#else
#define ARGON_NORETURN _Noreturn
#endif

typedef struct ArgonMemoryStats {
    uint64_t live_bytes;
    uint64_t live_objects;
    uint64_t peak_bytes;
    uint64_t peak_objects;
    uint64_t allocation_failures;
    uint64_t invalid_reference_operations;
    uint64_t reference_overflows;
} ArgonMemoryStats;

void __argon_memory_stats(ArgonMemoryStats* output);
void __argon_memory_stats_reset_peak(void);
uint64_t __argon_monotonic_time_ns(void);

void* __argon_allocate(uint64_t size, void (*destroy)(void*));
void __argon_retain(void* object);
void __argon_release(void* object);
void __argon_destroy(void* object);
void* __argon_enum_new(uint64_t tag, uint64_t payload_count,
                       const uint64_t* payload, const uint8_t* managed);
uint32_t __argon_enum_tag(void* value);
int __argon_enum_equal(void* left, void* right);
void* __argon_task_new(const void* result, uint64_t result_size,
                      void (*retain)(void*), void (*release)(void*));
void __argon_task_get(void* task, void* output, uint64_t result_size);
void __argon_print(const char* value);
void __argon_log(const char* value);
ARGON_NORETURN void __argon_panic(const char* message);
char* __argon_string_concat(const char* left, const char* right);
int __argon_string_compare(const char* left, const char* right);
uint64_t __argon_string_length(const char* value);

#ifdef __cplusplus
void* __argon_array_new(uint64_t count, uint64_t element_size,
                       void (*retain)(void*) = nullptr,
                       void (*release)(void*) = nullptr);
#else
void* __argon_array_new(uint64_t count, uint64_t element_size,
                       void (*retain)(void*), void (*release)(void*));
#endif
void* __argon_array_element_ptr(void* array, uint64_t index);
void __argon_array_set(void* array, uint64_t index, const void* value);
void __argon_array_get(void* array, uint64_t index, void* output);
uint64_t __argon_array_length(void* array);

void* __argon_iterator_begin(void* array);
int __argon_iterator_has_next(void* iterator);
void __argon_iterator_next(void* iterator, void* output);

#ifdef __cplusplus
}
#endif
#undef ARGON_NORETURN
