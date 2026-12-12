use std::fs::File;
use std::io::{Read, Write};

fn main() {
    let mut buf = vec![65u8; 65536];
    {
        let mut f = File::create("/tmp/bench_rs.bin").unwrap();
        for _ in 0..1600 {
            f.write_all(&buf).unwrap();
        }
    }
    let mut f = File::open("/tmp/bench_rs.bin").unwrap();
    let mut total = 0usize;
    loop {
        let n = f.read(&mut buf).unwrap();
        if n == 0 { break; }
        total += n;
    }
    println!("{}", total);
}
