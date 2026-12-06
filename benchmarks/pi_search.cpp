#define _GNU_SOURCE
#include <cstdio>

int main() {
    long long window = 0;
    long long index = 0;
    long long found = -1;

    while (index < 1000000) {
        int digit = ::getchar_unlocked();
        window = (window % 1000000) * 10 + digit - 48;

        if (index >= 6 && window == 8258901 && found == -1) {
            found = index - 6;
        }
        index = index + 1;
    }

    std::printf("match_index=%lld\n", found);
    return found == -1 ? 0 : 1;
}
