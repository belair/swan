#include "swan/runtime.h"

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

    return 0;
}
