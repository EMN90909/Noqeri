#pragma once

#include <cstdlib>
#include <iostream>

namespace noqeri_rev_test {

inline void check(bool condition, const char* expression, const char* file, int line) {
    if (condition) return;
    std::cerr << "REV check failed at " << file << ':' << line << ": " << expression << '\n';
    std::exit(EXIT_FAILURE);
}

} // namespace noqeri_rev_test

// Unlike <cassert>, this always evaluates the expression in Release builds.
// REV tests intentionally place I/O and stateful effect calls inside checks.
#define REV_CHECK(expression) \
    ::noqeri_rev_test::check(static_cast<bool>(expression), #expression, __FILE__, __LINE__)
