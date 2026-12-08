use std::time::{Duration, Instant};

const SOURCE: [i64; 10] = [91, 7, 42, 3, 88, 16, 55, 1, 73, 29];

fn quicksort(a: &mut [i64; 10], lo: isize, hi: isize) {
    let (mut i, mut j) = (lo, hi);
    let pivot = a[((lo + hi) / 2) as usize];
    while i <= j {
        while a[i as usize] < pivot { i += 1; }
        while a[j as usize] > pivot { j -= 1; }
        if i <= j {
            a.swap(i as usize, j as usize);
            i += 1;
            j -= 1;
        }
    }
    if lo < j { quicksort(a, lo, j); }
    if i < hi { quicksort(a, i, hi); }
}

fn main() {
    let deadline = Instant::now() + Duration::from_secs(10);
    let mut count: u64 = 0;
    let mut checksum: i64 = 0;
    while Instant::now() < deadline {
        for _ in 0..1024 {
            let mut values = SOURCE;
            quicksort(&mut values, 0, 9);
            let mut previous = values[0];
            for current in values.iter().skip(1) {
                assert!(previous <= *current, "validation failed");
                previous = *current;
            }
            checksum += values[0] + values[9];
            count += 1;
        }
    }
    println!("sorts={count}\nchecksum={checksum}");
}
