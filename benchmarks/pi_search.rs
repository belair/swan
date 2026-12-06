use std::ffi::c_char;

unsafe extern "C" {
    fn getchar_unlocked() -> i32;
    fn printf(format: *const c_char, value: i64) -> i32;
}

fn main() {
    let mut window: i64 = 0;
    let mut index: i64 = 0;
    let mut found: i64 = -1;

    unsafe {
        while index < 1_000_000 {
            let digit = getchar_unlocked();
            window = (window % 1_000_000) * 10 + i64::from(digit) - 48;

            if index >= 6 && window == 8_258_901 && found == -1 {
                found = index - 6;
            }
            index = index + 1;
        }

        printf(b"match_index=%lld\n\0".as_ptr().cast(), found);
    }

    std::process::exit(if found == -1 { 0 } else { 1 });
}
