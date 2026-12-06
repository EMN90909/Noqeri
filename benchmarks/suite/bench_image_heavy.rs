use std::time::Instant;
#[inline(never)]
fn bench_image() -> i64 {
    let mut pixels = vec![0i64; 1048576];
    for y in 0..1024 {
        for x in 0..1024 {
            let r = ((x + y * 3) % 256) as i64;
            let g = ((x * 7 + y * 13) % 256) as i64;
            let b = ((x + y) % 256) as i64;
            pixels[y * 1024 + x] = (r * 65536) + (g * 256) + b;
        }
    }
    pixels.iter().sum()
}
fn main() {
    let s = Instant::now();
    let res = bench_image();
    println!("Rust\timage_heavy\t{}\t{:.6}", res, s.elapsed().as_secs_f64());
}
