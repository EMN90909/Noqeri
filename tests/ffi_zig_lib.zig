// SPDX-License-Identifier: MIT OR Apache-2.0
export fn zig_dot_i64(a: [*]const i64, b: [*]const i64, len: usize) i64 {
    var acc: i64 = 0;
    var i: usize = 0;
    while (i < len) : (i += 1) {
        acc += a[i] * b[i];
    }
    return acc;
}

export fn zig_fma_f64(a: f64, b: f64, c: f64) f64 {
    return a * b + c;
}
