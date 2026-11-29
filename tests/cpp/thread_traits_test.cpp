#include "thread_traits.hpp"
#include <cstdlib>
#include <iostream>
using namespace noe;
static Type kind(TypeKind k){Type t;t.kind=k;return t;}
static Type record(const std::string& name){auto t=kind(TypeKind::Record);t.recordName=name;return t;}
static Type array(Type element){auto t=kind(TypeKind::Array);t.element=std::make_shared<Type>(element);t.count=4;return t;}
static void expect(bool value){if(!value)std::abort();}
int main(){
    ThreadTraitInference::Records records{
        {"Pair",{kind(TypeKind::Int),kind(TypeKind::Bool)}},
        {"Nested",{array(record("Pair")),kind(TypeKind::Float)}},
        {"Raw",{kind(TypeKind::Pointer)}},
        {"DeepRaw",{array(record("Raw"))}},
        {"Recursive",{record("Recursive")}},
        {"Left",{record("Right")}}, {"Right",{record("Left")}},
        {"UnknownField",{record("Missing")}}
    };
    ThreadTraitInference infer(records);
    for(auto value:{kind(TypeKind::Int),kind(TypeKind::Float),record("Pair"),record("Nested"),array(kind(TypeKind::U64))}) {
        auto t=infer.infer(value);expect(t.send&&t.sync);
    }
    for(auto value:{kind(TypeKind::Unknown),kind(TypeKind::String),kind(TypeKind::Pointer),kind(TypeKind::Slice),kind(TypeKind::List),kind(TypeKind::Generic),record("Raw"),record("DeepRaw"),record("Recursive"),record("Left"),record("UnknownField"),record("Missing"),kind(TypeKind::Array)}) {
        auto t=infer.infer(value);expect(!t.send&&!t.sync);
    }
    std::cout<<"thread trait tests passed\n";
}
