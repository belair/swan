#include "swan/runtime.h"

#include <cstdio>
#include <cstdint>
#include <limits>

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
