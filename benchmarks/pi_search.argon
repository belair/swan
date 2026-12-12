# Pi digit search benchmark.
# stdin contains exactly 1,000,000 decimal digits after the decimal point.

extern fn getchar_unlocked() -> int
extern fn printf(format str, value int) -> int

fn main() -> int
    var window int = 0
    var index int = 0
    var found int = -1

    while index < 1000000
        let digit int = getchar_unlocked()
        window = (window % 1000000) * 10 + digit - 48

        if index >= 6
            if window == 8258901
                if found == -1
                    found = index - 6

        index = index + 1

    printf("match_index=%lld\n", found)

    if found == -1
        return 0
    return 1
