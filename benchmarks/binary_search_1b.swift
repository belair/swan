@inline(never)
func lowerBound(_ target: Int64) -> Int64 {
    var low: Int64 = 0
    var high: Int64 = 1_000_000_000
    while low < high {
        let middle = low + (high - low) / 2
        let value = middle
        if value < target { low = middle + 1 } else { high = middle }
    }
    return low
}

var seed: Int64 = 1
var checksum: Int64 = 0
for _ in 0..<1_000_000 {
    seed = (seed * 48271) % 2_147_483_647
    let target = seed % 1_000_000_000
    checksum += lowerBound(target)
}
print("checksum=\(checksum)")
