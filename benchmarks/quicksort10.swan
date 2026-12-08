extern fn __swan_monotonic_time_ns() -> int
extern fn printf(format str, value int) -> int

fn main() -> int
    var count int = 0
    var start int = __swan_monotonic_time_ns()
    var checksum int = 0

    while __swan_monotonic_time_ns() - start < 10000000000
        var batch int = 0
        while batch < 1024
            var values Array<Int> = [91, 7, 42, 3, 88, 16, 55, 1, 73, 29]
            // Pack each [low, high] range into one integer. Bounds are 0..9,
            // so four bits per endpoint are sufficient and one stack access
            // replaces the two parallel low/high stack accesses.
            var range_stack Array<Int> = [0, 0, 0, 0, 0, 0, 0, 0, 0, 0]
            var top int = 0
            range_stack[0] = 9
    
            while top >= 0
                let packed_range int = range_stack[top]
                var low int = packed_range >> 4
                var high int = packed_range % 16
                top -= 1

                // Push only the smaller partition and continue sorting the
                // larger one in-place. This bounds pending stack depth and
                // avoids a second push/pop for every partition.
                while low < high
                    var i int = low
                    var j int = high
                    let middle int = (low + high) >> 1
                    let pivot int = values[middle]
                    while i <= j
                        while values[i] < pivot
                            i += 1
                        while values[j] > pivot
                            j -= 1
                        if i <= j
                            let temp int = values[i]
                            values[i] = values[j]
                            values[j] = temp
                            i += 1
                            j -= 1

                    if j - low < high - i
                        if low < j
                            top += 1
                            range_stack[top] = low * 16 + j
                        low = i
                    else
                        if i < high
                            top += 1
                            range_stack[top] = i * 16 + high
                        high = j
    
            var previous int = values[0]
            var index int = 1
            var valid int = 1
            while index < 10
                let current int = values[index]
                if previous > current
                    valid = 0
                previous = current
                index += 1
    
            if valid == 0
                printf("validation_failed=%lld\n", count)
                return 1
    
            checksum += values[0] + values[9]
            count += 1
            batch += 1
    
        
    printf("sorts=%lld\n", count)
    printf("checksum=%lld\n", checksum)
    return 0
