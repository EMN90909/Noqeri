// SPDX-License-Identifier: MIT OR Apache-2.0
#pragma once

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <unordered_map>

namespace noqeri::mini_miri {

enum class BorrowKind { Shared, Mutable };

struct Allocation {
    std::uint64_t id = 0;
    std::uintptr_t base = 0;
    std::size_t size = 0;
    bool live = false;
    std::size_t sharedBorrows = 0;
    bool mutableBorrow = false;
};

class Machine {
public:
    std::uint64_t allocate(std::uintptr_t base, std::size_t size) {
        if (!base || !size) throw std::runtime_error("Mini-Miri: invalid allocation");
        const auto id = nextId_++;
        allocations_.emplace(id, Allocation{id, base, size, true, 0, false});
        return id;
    }

    void release(std::uint64_t id) {
        auto &a = get(id);
        if (!a.live) throw std::runtime_error("Mini-Miri: use after free");
        if (a.sharedBorrows || a.mutableBorrow) throw std::runtime_error("Mini-Miri: allocation has live borrows");
        a.live = false;
    }

    void borrow(std::uint64_t id, BorrowKind kind) {
        auto &a = get(id);
        if (!a.live) throw std::runtime_error("Mini-Miri: borrow from dead allocation");
        if (kind == BorrowKind::Mutable) {
            if (a.mutableBorrow || a.sharedBorrows) throw std::runtime_error("Mini-Miri: mutable/shared borrow conflict");
            a.mutableBorrow = true;
        } else {
            if (a.mutableBorrow) throw std::runtime_error("Mini-Miri: shared/mutable borrow conflict");
            ++a.sharedBorrows;
        }
    }

    void endBorrow(std::uint64_t id, BorrowKind kind) {
        auto &a = get(id);
        if (kind == BorrowKind::Mutable) {
            if (!a.mutableBorrow) throw std::runtime_error("Mini-Miri: invalid mutable borrow end");
            a.mutableBorrow = false;
        } else {
            if (!a.sharedBorrows) throw std::runtime_error("Mini-Miri: invalid shared borrow end");
            --a.sharedBorrows;
        }
    }

    void access(std::uint64_t id, std::size_t offset, std::size_t width, bool write) const {
        const auto &a = get(id);
        if (!a.live || offset > a.size || width > a.size - offset)
            throw std::runtime_error("Mini-Miri: out-of-bounds access");
        if (write && a.sharedBorrows) throw std::runtime_error("Mini-Miri: write while shared borrow is live");
    }

    const Allocation &allocation(std::uint64_t id) const { return get(id); }

private:
    Allocation &get(std::uint64_t id) {
        auto it = allocations_.find(id);
        if (it == allocations_.end()) throw std::runtime_error("Mini-Miri: unknown allocation");
        return it->second;
    }
    const Allocation &get(std::uint64_t id) const {
        auto it = allocations_.find(id);
        if (it == allocations_.end()) throw std::runtime_error("Mini-Miri: unknown allocation");
        return it->second;
    }
    std::uint64_t nextId_ = 1;
    std::unordered_map<std::uint64_t, Allocation> allocations_;
};

} // namespace noqeri::mini_miri
