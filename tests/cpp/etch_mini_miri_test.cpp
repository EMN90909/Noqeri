// SPDX-License-Identifier: MIT OR Apache-2.0
#include "noqeri/etch.hpp"
#include "noqeri/mini_miri.hpp"
#include <cassert>
#include <cstdint>
#include <iostream>

int main() {
    noqeri::etch::Cache cache;
    const noqeri::etch::Key key{"matmul", "f16", "avx2", 42};
    const auto first = cache.intern(key);
    assert(!first.empty());
    assert(cache.intern(key) == first && cache.size() == 1);

    noqeri::mini_miri::Machine miri;
    const auto id = miri.allocate(0x1000, 64);
    miri.borrow(id, noqeri::mini_miri::BorrowKind::Shared);
    miri.access(id, 0, 8, false);
    bool rejected = false;
    try { miri.access(id, 0, 8, true); } catch (...) { rejected = true; }
    assert(rejected);
    miri.endBorrow(id, noqeri::mini_miri::BorrowKind::Shared);
    miri.borrow(id, noqeri::mini_miri::BorrowKind::Mutable);
    miri.access(id, 8, 8, true);
    miri.endBorrow(id, noqeri::mini_miri::BorrowKind::Mutable);
    miri.release(id);
    std::cout << "Etch cache and Mini-Miri checks passed\n";
}
