#include <iostream>
#include <cstdint>
#include <chrono>
#include <iomanip>
int64_t bench_modulo(int64_t iterations) {
    int64_t sum = 0;
    for (int64_t i = 1; i <= iterations; ++i) sum += (i * 37 + 13) % 997;
    return sum;
}
int main() {
    auto s = std::chrono::steady_clock::now();
    int64_t res = bench_modulo(100000000);
    auto e = std::chrono::steady_clock::now();
    double elapsed = std::chrono::duration<double>(e - s).count();
    std::cout << "C++\tmodulo_heavy\t" << res << "\t" << std::fixed << std::setprecision(6) << elapsed << "\n";
    return 0;
}
