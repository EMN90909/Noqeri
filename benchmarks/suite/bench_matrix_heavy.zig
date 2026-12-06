const std = @import("std");
fn bench_matrix() !i64 {
    const a = try std.heap.page_allocator.alloc(i64, 262144);
    defer std.heap.page_allocator.free(a);
    const b = try std.heap.page_allocator.alloc(i64, 262144);
    defer std.heap.page_allocator.free(b);
    const c = try std.heap.page_allocator.alloc(i64, 262144);
    defer std.heap.page_allocator.free(c);
    var i: usize = 0;
    while (i < 512) : (i += 1) {
        var j: usize = 0;
        while (j < 512) : (j += 1) {
            a[i * 512 + j] = @intCast((i + j) % 100);
            b[i * 512 + j] = @intCast((i * j + 1) % 100);
            c[i * 512 + j] = 0;
        }
    }
    i = 0;
    while (i < 512) : (i += 1) {
        var k: usize = 0;
        while (k < 512) : (k += 1) {
            const r = a[i * 512 + k];
            var j: usize = 0;
            while (j < 512) : (j += 1) c[i * 512 + j] += r * b[k * 512 + j];
        }
    }
    var total: i64 = 0;
    for (c) |v| total += v;
    return total;
}
pub fn main() !void {
    var timer = try std.time.Timer.start();
    const res = try bench_matrix();
    const elapsed = @as(f64, @floatFromInt(timer.read())) / 1e9;
    std.debug.print("Zig\tmatrix_heavy\t{d}\t{d:.6}\n", .{ res, elapsed });
}
