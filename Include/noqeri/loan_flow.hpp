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
class LoanFlow {
public:
    LoanRoots roots(BindingId id) const {
        auto it=loans_.find(id);
        if(it!=loans_.end()) return it->second;
        return id?LoanRoots{id}:LoanRoots{};
    }
    bool isView(BindingId id) const { return loans_.count(id)!=0; }
    void bind(BindingId id, LoanRoots origins) {
        if(!id)return;
        if(origins.empty())loans_.erase(id);
        else loans_[id]=std::move(origins);
    }
    void leave(BindingId id) { loans_.erase(id); }
    // At a join retain every possible origin, including the ordinary binding
    // if only one branch created a loan. Never discard a loan at a join.
    void merge(const LoanFlow& other) {
        const auto original=loans_;
        for(auto& entry:loans_) {
            auto roots=other.roots(entry.first);
            entry.second.insert(roots.begin(),roots.end());
        }
        for(const auto& entry:other.loans_)if(!original.count(entry.first)) {
            auto roots=entry.second;roots.insert(entry.first);
            loans_.emplace(entry.first,std::move(roots));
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
    // Return bindings which currently carry a borrow. The lexical checker
    // uses this to expire non-lexical loans at their last use.
    std::vector<BindingId> borrowers() const {
        std::vector<BindingId> result;
        result.reserve(loans_.size());
        for (const auto& entry:loans_) result.push_back(entry.first);
        return result;
    }
    bool operator==(const LoanFlow& other)const {return loans_==other.loans_;}
private:
    std::map<BindingId,LoanRoots> loans_;
};
} // namespace noe::detail
