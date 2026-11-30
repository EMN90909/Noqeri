#pragma once
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <stdexcept>
#include <vector>

namespace noe::detail {
// Interpreter address ranges with stable per-run allocation identities. This
// is a runtime allocation/provenance ledger; compile-time borrow proofs remain
// the responsibility of Leash and the front end. All bounds arithmetic uses
// subtraction so a malicious width cannot wrap around.
class CheckedRegions {
public:
    using AllocationId = std::uint64_t;
    void add(std::uintptr_t base, std::size_t size) {
        if (!base || !size || size-1 > std::numeric_limits<std::uintptr_t>::max()-base)
            throw std::runtime_error("invalid checked memory region");
        auto next=regions_.lower_bound(base);
        if (next!=regions_.end() && next->first-base<size)
            throw std::runtime_error("overlapping checked memory regions");
        if (next!=regions_.begin()) {
            auto prev=next; --prev;
            if (base-prev->first<prev->second.size)
                throw std::runtime_error("overlapping checked memory regions");
        }
        regions_.emplace_hint(next,base,Region{size,nextId_++});
    }
    void remove(std::uintptr_t base) noexcept { regions_.erase(base); }
    void clear() noexcept { regions_.clear(); nextId_=1; }
    bool contains(std::uintptr_t address, std::size_t width) const {
        if (!address || !width) return false;
        auto it=regions_.upper_bound(address);
        if (it==regions_.begin()) return false;
        --it;
        const auto offset=address-it->first;
        return offset<it->second.size && width<=it->second.size-offset;
    }
    void require(std::uintptr_t address, std::size_t width) const {
        if (!contains(address,width))
            throw std::runtime_error("checked memory access outside a live allocation");
    }
    AllocationId allocationId(std::uintptr_t address, std::size_t width=1) const {
        require(address,width);
        auto it=regions_.upper_bound(address);--it;
        return it->second.id;
    }
private:
    struct Region { std::size_t size=0; AllocationId id=0; };
    std::map<std::uintptr_t,Region> regions_;
    AllocationId nextId_=1;
};

// Address-taken interpreter locals live only as long as their call frame.
class CheckedFrame {
public:
    explicit CheckedFrame(CheckedRegions& regions):regions_(regions){}
    CheckedFrame(const CheckedFrame&)=delete;
    CheckedFrame& operator=(const CheckedFrame&)=delete;
    ~CheckedFrame(){ for (auto base:bases_) regions_.remove(base); }
    void add(std::uintptr_t base, std::size_t size) {
        bases_.push_back(base);
        try { regions_.add(base,size); }
        catch (...) { bases_.pop_back(); throw; }
    }
private:
    CheckedRegions& regions_;
    std::vector<std::uintptr_t> bases_;
};
} // namespace noe::detail
