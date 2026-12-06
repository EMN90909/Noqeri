#include <iostream>
#include <vector>
#include <cstdint>
#include <chrono>
#include <iomanip>

int64_t bench_bandwidth(int64_t n) {
    std::vector<int64_t> a((size_t)n);
    for (int64_t i = 0; i < n; ++i) a[i] = (i * 7 + 3) % 1000;
    for (int64_t i = 0; i < n; ++i) a[i] = a[i] * 3 + 1;
    int64_t sum = 0;
    for (int64_t i = 0; i < n; ++i) sum += a[i];
    return sum;
}

int main() {
    auto s = std::chrono::steady_clock::now();
    int64_t res = bench_bandwidth(8388608);
    auto e = std::chrono::steady_clock::now();
    double elapsed = std::chrono::duration<double>(e - s).count();
    std::cout << "C++\tbandwidth\t" << res << "\t" << std::fixed << std::setprecision(6) << elapsed << "\n";
    return 0;
}
