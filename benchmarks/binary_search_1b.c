#include <stdint.h>
#include <stdio.h>

static int64_t lower_bound(int64_t target) {
    int64_t low = 0;
    int64_t high = INT64_C(1000000000);
    while (low < high) {
        int64_t middle = low + (high - low) / 2;
        int64_t value = middle;
        if (value < target) low = middle + 1;
        else high = middle;
    }
    return low;
}

int main(void) {
    int64_t seed = 1, checksum = 0;
    for (int64_t query = 0; query < 1000000; ++query) {
        seed = (seed * 48271) % 2147483647;
        int64_t target = seed % 1000000000;
        checksum += lower_bound(target);
    }
    printf("checksum=%lld\n", (long long)checksum);
    return 0;
}
