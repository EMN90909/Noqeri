use std::time::Instant;

#[inline(never)]
fn bench_bandwidth(n: usize) -> i64 {
    let mut a = vec![0i64; n];
    for i in 0..n {
        a[i] = ((i as i64) * 7 + 3) % 1000;
    }
    for i in 0..n {
        a[i] = a[i] * 3 + 1;
    }
    let mut sum: i64 = 0;
    for i in 0..n {
        sum += a[i];
    }
    sum
}

fn main() {
    let s = Instant::now();
    let res = bench_bandwidth(8388608);
    let elapsed = s.elapsed().as_secs_f64();
    println!("Rust\tbandwidth\t{}\t{:.6}", res, elapsed);
}
