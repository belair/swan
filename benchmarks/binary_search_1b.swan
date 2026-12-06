# Binary search over a sorted virtual dataset containing 1,000,000,000 integers.
# Element at index i is i. This avoids allocating 4 GB merely to represent
# a dataset whose sorted values are exactly its indices.

extern fn printf(format str, value int) -> int

fn lower_bound(target int) -> int
    var low int = 0
    var high int = 1000000000
    while low < high
        let middle int = low + ((high - low) >> 1)
        let value int = middle
        if value < target
            low = middle + 1
        else
            high = middle
    return low

fn main() -> int
    var seed int = 1
    var checksum int = 0
    var query int = 0
    while query < 1000000
        seed = (seed * 48271) % 2147483647
        let target int = seed % 1000000000
        checksum = checksum + lower_bound(target)
        query = query + 1
    printf("checksum=%lld\n", checksum)
    return 0
