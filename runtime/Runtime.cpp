#include <cstdio>

extern "C" void __swan_print(const char* value) {
    if (value) std::fputs(value, stdout);
    std::fflush(stdout);
}

extern "C" void __swan_log(const char* value) {
    if (value) std::fputs(value, stderr);
    std::fputc('\n', stderr);
    std::fflush(stderr);
}
