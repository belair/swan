package main

import (
	"fmt"
	"time"
)

var source = [10]int{91, 7, 42, 3, 88, 16, 55, 1, 73, 29}

func quicksort(a *[10]int, lo, hi int) {
	for lo < hi {
		i, j := lo, hi
		pivot := a[(lo+hi)/2]
		for i <= j {
			for a[i] < pivot { i++ }
			for a[j] > pivot { j-- }
			if i <= j { a[i], a[j] = a[j], a[i]; i++; j-- }
		}
		if j-lo < hi-i {
			if lo < j { quicksort(a, lo, j) }
			lo = i
		} else {
			if i < hi { quicksort(a, i, hi) }
			hi = j
		}
	}
}

func main() {
	deadline := time.Now().Add(10 * time.Second)
	count, checksum := uint64(0), 0
	for time.Now().Before(deadline) {
		for batch := 0; batch < 1024; batch++ {
			values := source
			quicksort(&values, 0, len(values)-1)
			previous := values[0]
			for i := 1; i < len(values); i++ {
				current := values[i]
				if previous > current { panic("validation failed") }
				previous = current
			}
			checksum += values[0] + values[len(values)-1]
			count++
		}
	}
	fmt.Printf("sorts=%d\nchecksum=%d\n", count, checksum)
}
