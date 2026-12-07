#pragma once
#include <cstddef>
#include <map>
#include <set>
#include <utility>
#include <vector>

namespace noe::detail {
// Binding identities are assigned by the AST walker, not by variable names.
using BindingId = std::size_t;
using LoanRoots = std::set<BindingId>;

enum class OwnershipState {
    Owned,
    Moved,
    MaybeMoved
};

class LoanFlow {
public:
    LoanRoots roots(BindingId id) const {
        auto it=loans_.find(id);
        if(it!=loans_.end()) return it->second;
        return id?LoanRoots{id}:LoanRoots{};
    }
    bool isView(BindingId id) const { return loans_.count(id)!=0; }
    bool isExclusive(BindingId id) const { return exclusive_.count(id)!=0; }

    OwnershipState ownership(BindingId id) const {
        auto it=moved_.find(id);
        return it==moved_.end()?OwnershipState::Owned:it->second;
    }
    bool isMoved(BindingId id) const {
        auto s=ownership(id);
        return s==OwnershipState::Moved||s==OwnershipState::MaybeMoved;
    }
    void markMoved(BindingId id) {
        if(!id)return;
        moved_[id]=OwnershipState::Moved;
    }
    void markOwned(BindingId id) {
        if(!id)return;
        moved_.erase(id);
    }

    void bind(BindingId id, LoanRoots origins, bool exclusive=false) {
        if(!id)return;
        moved_.erase(id);
        if(origins.empty()) {
            loans_.erase(id);
            exclusive_.erase(id);
        } else {
            loans_[id]=std::move(origins);
            if(exclusive) exclusive_.insert(id);
            else exclusive_.erase(id);
        }
    }
    void leave(BindingId id) {
        loans_.erase(id);
        exclusive_.erase(id);
    }

    // At a join retain every possible origin, including the ordinary binding
    // if only one branch created a loan. Never discard a loan at a join.
    void merge(const LoanFlow& other) {
        const auto original=loans_;
        for(auto& entry:loans_) {
            auto roots=other.roots(entry.first);
            entry.second.insert(roots.begin(),roots.end());
            if(other.isExclusive(entry.first)) exclusive_.insert(entry.first);
        }
        for(const auto& entry:other.loans_)if(!original.count(entry.first)) {
            auto roots=entry.second;roots.insert(entry.first);
            loans_.emplace(entry.first,std::move(roots));
            if(other.isExclusive(entry.first)) exclusive_.insert(entry.first);
        }
        // Monotone ownership-move join: Owned + Moved -> MaybeMoved
        std::set<BindingId> allMoved;
        for(const auto& kv:moved_) allMoved.insert(kv.first);
        for(const auto& kv:other.moved_) allMoved.insert(kv.first);
        for(const auto id:allMoved) {
            const auto a=ownership(id);
            const auto b=other.ownership(id);
            if(a==OwnershipState::Moved&&b==OwnershipState::Moved) moved_[id]=OwnershipState::Moved;
            else moved_[id]=OwnershipState::MaybeMoved;
        }
    }

    bool conflicts(BindingId writer, bool rebind=false) const {
        if(!writer)return false;
        if(rebind&&isView(writer))return false;
        auto origins=roots(writer);
        for(const auto& entry:loans_) {
            if(entry.first==writer)continue;
            for(auto root:origins)if(entry.second.count(root))return true;
        }
        return false;
    }

    // Shared borrow (&x) conflicts with any active exclusive (&mut x) borrow on the same root.
    bool conflictsWithSharedBorrow(const LoanRoots& origins, BindingId self=0) const {
        for(const auto& entry:loans_) {
            if(entry.first==self||!isExclusive(entry.first))continue;
            for(auto root:origins)if(entry.second.count(root))return true;
        }
        return false;
    }

    // Exclusive borrow (&mut x) conflicts with any active shared or exclusive borrow on the same root.
    bool conflictsWithExclusiveBorrow(const LoanRoots& origins, BindingId self=0) const {
        for(const auto& entry:loans_) {
            if(entry.first==self)continue;
            for(auto root:origins)if(entry.second.count(root))return true;
        }
        return false;
    }

    // Return bindings which currently carry a borrow. The lexical checker
    // uses this to expire non-lexical loans at their last use.
    std::vector<BindingId> borrowers() const {
        std::vector<BindingId> result;
        result.reserve(loans_.size());
        for (const auto& entry:loans_) result.push_back(entry.first);
        return result;
    }
    bool operator==(const LoanFlow& other)const {
        return loans_==other.loans_&&exclusive_==other.exclusive_&&moved_==other.moved_;
    }
private:
    std::map<BindingId,LoanRoots> loans_;
    std::set<BindingId> exclusive_;
    std::map<BindingId,OwnershipState> moved_;
};
} // namespace noe::detail
