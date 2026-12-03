#pragma once
#include "types.hpp"
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace noe {
struct ThreadTraits { bool send=false, sync=false; };
// Structural eligibility only: the caller must still enforce ownership
// transfer and read-only sharing. Unknown and address-bearing types fail closed.
class ThreadTraitInference {
public:
    using Records=std::unordered_map<std::string,std::vector<Type>>;
    explicit ThreadTraitInference(const Records& records):records_(records){}
    ThreadTraits infer(const Type& type) const {
        std::unordered_set<std::string> active;
        return infer(type,active);
    }
private:
    ThreadTraits infer(const Type& type,std::unordered_set<std::string>& active) const {
        switch(type.kind) {
            case TypeKind::Bool:case TypeKind::I8:case TypeKind::I16:case TypeKind::I32:case TypeKind::I64:
            case TypeKind::U8:case TypeKind::U16:case TypeKind::U32:case TypeKind::U64:
            case TypeKind::Isize:case TypeKind::Usize:case TypeKind::Int:case TypeKind::Float:
                return {true,true};
            case TypeKind::Array:
                return type.element?infer(*type.element,active):ThreadTraits{};
            case TypeKind::List: {
                // A growable list is transferable when its elements are
                // transferable, but it is not implicitly shareable: the
                // handle denotes unique mutable storage. Callers must use an
                // explicit clone or synchronised collection API for Sync.
                const auto element=type.element?infer(*type.element,active):ThreadTraits{};
                return {element.send,false};
            }
            case TypeKind::Record: {
                auto it=records_.find(type.recordName);
                if(it==records_.end()||!active.insert(type.recordName).second)return {};
                ThreadTraits result{true,true};
                for(const auto& field:it->second) {
                    const auto traits=infer(field,active);
                    result.send=result.send&&traits.send;
                    result.sync=result.sync&&traits.sync;
                }
                active.erase(type.recordName);
                return result;
            }
            default:return {};
        }
    }
    const Records& records_;
};
} // namespace noe
