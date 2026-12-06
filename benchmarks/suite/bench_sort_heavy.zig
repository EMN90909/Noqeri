const std = @import("std");
fn bench_sort() i64 {
    var arr: [8000]i64 = undefined;
    var seed: i64 = 12345;
    var i: usize = 0;
    while (i < 8000) : (i += 1) {
        seed = @mod(seed * 1103515245 + 12345, 2147483648);
        arr[i] = @mod(seed, 100000);
    }
    var j: usize = 1;
    while (j < 8000) : (j += 1) {
        const key = arr[j];
        var k: isize = @as(isize, @intCast(j)) - 1;
        while (k >= 0 and arr[@intCast(k)] > key) : (k -= 1) {
            arr[@intCast(k + 1)] = arr[@intCast(k)];
        }
        arr[@intCast(k + 1)] = key;
    }
    var cs: i64 = 0;
    var idx: usize = 0;
    while (idx < 8000) : (idx += 1) {
        if (idx < 8000 - 1 and arr[idx] > arr[idx + 1]) return -1;
        cs += arr[idx] * @as(i64, @intCast(idx + 1));
    }
    return cs;
}
pub fn main() !void {
    var timer = try std.time.Timer.start();
    const res = bench_sort();
    const elapsed = @as(f64, @floatFromInt(timer.read())) / 1e9;
    std.debug.print("Zig\tsort_heavy\t{d}\t{d:.6}\n", .{ res, elapsed });
}
