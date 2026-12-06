#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

void* __swan_allocate(size_t size, void (*destroy)(void*));
void __swan_retain(void* object);
void __swan_release(void* object);
void __swan_destroy(void* object);

#ifdef __cplusplus
}
#endif
