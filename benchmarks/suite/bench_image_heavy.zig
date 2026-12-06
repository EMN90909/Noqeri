const std = @import("std");
fn bench_image() !i64 {
    const pixels = try std.heap.page_allocator.alloc(i64, 1048576);
    defer std.heap.page_allocator.free(pixels);
    var y: usize = 0;
    while (y < 1024) : (y += 1) {
        var x: usize = 0;
        while (x < 1024) : (x += 1) {
            const r: i64 = @intCast((x + y * 3) % 256);
            const g: i64 = @intCast((x * 7 + y * 13) % 256);
            const b: i64 = @intCast((x + y) % 256);
            pixels[y * 1024 + x] = (r * 65536) + (g * 256) + b;
        }
    }
    var cs: i64 = 0;
    for (pixels) |p| cs += p;
    return cs;
}
pub fn main() !void {
    var timer = try std.time.Timer.start();
    const res = try bench_image();
    const elapsed = @as(f64, @floatFromInt(timer.read())) / 1e9;
    std.debug.print("Zig\timage_heavy\t{d}\t{d:.6}\n", .{ res, elapsed });
}
