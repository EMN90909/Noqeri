use std::time::Instant;
#[inline(never)]
fn bench_sort() -> i64 {
    let mut arr = [0i64; 8000];
    let mut seed: i64 = 12345;
    for i in 0..8000 {
        seed = (seed * 1103515245 + 12345) % 2147483648;
        arr[i] = seed % 100000;
    }
    for j in 1..8000 {
        let key = arr[j];
        let mut k = j as isize - 1;
        while k >= 0 && arr[k as usize] > key {
            arr[(k + 1) as usize] = arr[k as usize];
            k -= 1;
        }
        arr[(k + 1) as usize] = key;
    }
    let mut cs: i64 = 0;
    for idx in 0..8000 {
        if idx < 8000 - 1 && arr[idx] > arr[idx + 1] { return -1; }
        cs += arr[idx] * (idx as i64 + 1);
    }
    cs
}
fn main() {
    let s = Instant::now();
    let res = bench_sort();
    println!("Rust\tsort_heavy\t{}\t{:.6}", res, s.elapsed().as_secs_f64());
}
