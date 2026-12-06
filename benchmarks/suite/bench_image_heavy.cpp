#include <iostream>
#include <vector>
#include <cstdint>
#include <chrono>
#include <iomanip>
int64_t bench_image() {
    std::vector<int64_t> pixels(1048576);
    for (int64_t y = 0; y < 1024; ++y)
        for (int64_t x = 0; x < 1024; ++x) {
            int64_t r = (x + y * 3) % 256;
            int64_t g = (x * 7 + y * 13) % 256;
            int64_t b = (x + y) % 256;
            pixels[y * 1024 + x] = (r * 65536) + (g * 256) + b;
        }
    int64_t cs = 0;
    for (int64_t i = 0; i < 1048576; ++i) cs += pixels[i];
    return cs;
}
int main() {
    auto s = std::chrono::steady_clock::now();
    int64_t res = bench_image();
    auto e = std::chrono::steady_clock::now();
    double elapsed = std::chrono::duration<double>(e - s).count();
    std::cout << "C++\timage_heavy\t" << res << "\t" << std::fixed << std::setprecision(6) << elapsed << "\n";
    return 0;
}
