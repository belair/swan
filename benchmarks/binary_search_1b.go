package main

import "fmt"

func lowerBound(target int64) int64 {
    low, high := int64(0), int64(1_000_000_000)
    for low < high {
        middle := low + (high-low)/2
        value := middle
        if value < target { low = middle + 1 } else { high = middle }
    }
    return low
}

func main() {
    seed, checksum := int64(1), int64(0)
    for query := 0; query < 1_000_000; query++ {
        seed = (seed * 48271) % 2_147_483_647
        target := seed % 1_000_000_000
        checksum += lowerBound(target)
    }
    fmt.Printf("checksum=%d\n", checksum)
}
