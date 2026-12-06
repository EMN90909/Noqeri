#include <iostream>
#include <vector>
#include <cstdint>
#include <chrono>
#include <iomanip>
int64_t bench_matrix() {
    std::vector<int64_t> A(262144), B(262144), C(262144, 0);
    for (int64_t i = 0; i < 512; ++i)
        for (int64_t j = 0; j < 512; ++j) {
            A[i * 512 + j] = (i + j) % 100;
            B[i * 512 + j] = (i * j + 1) % 100;
        }
    for (int64_t i = 0; i < 512; ++i)
        for (int64_t k = 0; k < 512; ++k) {
            int64_t r = A[i * 512 + k];
            for (int64_t j = 0; j < 512; ++j) C[i * 512 + j] += r * B[k * 512 + j];
        }
    int64_t total = 0;
    for (int64_t idx = 0; idx < 262144; ++idx) total += C[idx];
    return total;
}
int main() {
    auto s = std::chrono::steady_clock::now();
    int64_t res = bench_matrix();
    auto e = std::chrono::steady_clock::now();
    double elapsed = std::chrono::duration<double>(e - s).count();
    std::cout << "C++\tmatrix_heavy\t" << res << "\t" << std::fixed << std::setprecision(6) << elapsed << "\n";
    return 0;
}
