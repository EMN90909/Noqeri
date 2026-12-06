use std::time::Instant;
#[inline(never)]
fn bench_modulo(iterations: i64) -> i64 {
    let mut sum: i64 = 0;
    for i in 1..=iterations { sum += (i * 37 + 13) % 997; }
    sum
}
fn main() {
    let s = Instant::now();
    let res = bench_modulo(100000000);
    println!("Rust\tmodulo_heavy\t{}\t{:.6}", res, s.elapsed().as_secs_f64());
}
