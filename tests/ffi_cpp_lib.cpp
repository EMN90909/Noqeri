// SPDX-License-Identifier: MIT OR Apache-2.0
#include <cstdint>
#include <numeric>
#include <string>
#include <vector>

extern "C" {

int64_t cpp_weighted_sum(const int64_t* data, size_t len, int64_t factor) {
    if (!data || len == 0) return 0;
    std::vector<int64_t> buf(data, data + len);
    int64_t acc = std::accumulate(buf.begin(), buf.end(), int64_t{0});
    return acc * factor;
}

int64_t cpp_string_hash_len(const char* s) {
    if (!s) return -1;
    std::string str(s);
    return static_cast<int64_t>(str.size());
}

}
