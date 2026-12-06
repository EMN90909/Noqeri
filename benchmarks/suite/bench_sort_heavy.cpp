#include <iostream>
#include <cstdint>
#include <chrono>
#include <iomanip>
int64_t bench_sort() {
    int64_t arr[8000];
    int64_t seed = 12345;
    for (int64_t i = 0; i < 8000; ++i) {
        seed = (seed * 1103515245 + 12345) % 2147483648;
        arr[i] = seed % 100000;
    }
    for (int64_t j = 1; j < 8000; ++j) {
        int64_t key = arr[j], k = j - 1;
        while (k >= 0 && arr[k] > key) { arr[k + 1] = arr[k]; --k; }
        arr[k + 1] = key;
    }
    int64_t cs = 0;
    for (int64_t idx = 0; idx < 8000; ++idx) {
        if (idx < 8000 - 1 && arr[idx] > arr[idx + 1]) return -1;
        cs += arr[idx] * (idx + 1);
    }
    return cs;
}
int main() {
    auto s = std::chrono::steady_clock::now();
    int64_t res = bench_sort();
    auto e = std::chrono::steady_clock::now();
    double elapsed = std::chrono::duration<double>(e - s).count();
    std::cout << "C++\tsort_heavy\t" << res << "\t" << std::fixed << std::setprecision(6) << elapsed << "\n";
    return 0;
}
