fn lower_bound(target: i64) -> i64 {
    let mut low = 0_i64;
    let mut high = 1_000_000_000_i64;
    while low < high {
        let middle = low + (high - low) / 2;
        let value = middle;
        if value < target { low = middle + 1; } else { high = middle; }
    }
    low
}

fn main() {
    let mut seed = 1_i64;
    let mut checksum = 0_i64;
    for _ in 0..1_000_000 {
        seed = (seed * 48271) % 2_147_483_647;
        let target = seed % 1_000_000_000;
        checksum += lower_bound(target);
    }
    println!("checksum={}", checksum);
}
