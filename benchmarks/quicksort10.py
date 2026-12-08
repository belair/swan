import time

SOURCE = [91, 7, 42, 3, 88, 16, 55, 1, 73, 29]

def quicksort(a, lo, hi):
    while lo < hi:
        i, j = lo, hi
        pivot = a[(lo + hi) // 2]
        while i <= j:
            while a[i] < pivot:
                i += 1
            while a[j] > pivot:
                j -= 1
            if i <= j:
                a[i], a[j] = a[j], a[i]
                i += 1
                j -= 1
        if j - lo < hi - i:
            if lo < j:
                quicksort(a, lo, j)
            lo = i
        else:
            if i < hi:
                quicksort(a, i, hi)
            hi = j

deadline = time.perf_counter() + 10.0
count = checksum = 0
while time.perf_counter() < deadline:
    for _ in range(1024):
        values = SOURCE.copy()
        quicksort(values, 0, len(values) - 1)
        previous = values[0]
        for index in range(1, len(values)):
            current = values[index]
            if previous > current:
                raise SystemExit("validation failed")
            previous = current
        checksum += values[0] + values[-1]
        count += 1
print(f"sorts={count}")
print(f"checksum={checksum}")
