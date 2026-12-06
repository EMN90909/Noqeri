const std = @import("std");

fn bench_bandwidth(n: usize) !i64 {
    var a = try std.heap.page_allocator.alloc(i64, n);
    defer std.heap.page_allocator.free(a);
    var i: usize = 0;
    while (i < n) : (i += 1) {
        a[i] = @mod(@as(i64, @intCast(i)) * 7 + 3, 1000);
    }
    i = 0;
    while (i < n) : (i += 1) {
        a[i] = a[i] * 3 + 1;
    }
    var sum: i64 = 0;
    i = 0;
    while (i < n) : (i += 1) {
        sum += a[i];
    }
    return sum;
}

pub fn main() !void {
    var timer = try std.time.Timer.start();
    const res = try bench_bandwidth(8388608);
    const elapsed = @as(f64, @floatFromInt(timer.read())) / 1e9;
    std.debug.print("Zig\tbandwidth\t{d}\t{d:.6}\n", .{ res, elapsed });
}
