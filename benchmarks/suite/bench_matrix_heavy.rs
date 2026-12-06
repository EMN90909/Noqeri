use std::time::Instant;
#[inline(never)]
fn bench_matrix() -> i64 {
    let mut a = vec![0i64; 262144];
    let mut b = vec![0i64; 262144];
    let mut c = vec![0i64; 262144];
    for i in 0..512 {
        for j in 0..512 {
            a[i * 512 + j] = ((i + j) % 100) as i64;
            b[i * 512 + j] = ((i * j + 1) % 100) as i64;
        }
    }
    for i in 0..512 {
        for k in 0..512 {
            let r = a[i * 512 + k];
            for j in 0..512 {
                c[i * 512 + j] += r * b[k * 512 + j];
            }
        }
    }
    c.iter().sum()
}
fn main() {
    let s = Instant::now();
    let res = bench_matrix();
    println!("Rust\tmatrix_heavy\t{}\t{:.6}", res, s.elapsed().as_secs_f64());
}
