#include "loan_flow.hpp"
#include <cstdlib>
#include <iostream>
static void expect(bool value){if(!value)std::abort();}
int main(){
    using noe::detail::LoanFlow;
    LoanFlow state;
    state.bind(2,state.roots(1));
    expect(state.conflicts(1));expect(!state.conflicts(2));
    state.bind(3,state.roots(2));
    expect(state.conflicts(2));expect(state.conflicts(3));
    expect(!state.conflicts(2,true));
    state.leave(3);expect(!state.conflicts(2));
    auto branch=state;branch.bind(2,branch.roots(4));
    state.merge(branch);expect(state.conflicts(1));expect(state.conflicts(4));
    expect(!state.conflicts(5)); // unrelated, potentially shadowed name
    auto copy=state;state.merge(copy);expect(state==copy);
    state.leave(2);expect(!state.conflicts(1));expect(!state.conflicts(4));
    LoanFlow empty,maybe;maybe.bind(2,maybe.roots(1));empty.merge(maybe);
    expect(empty.conflicts(1));expect(empty.roots(2).count(2)==1);
    auto before=empty;empty.merge(maybe);expect(empty==before);
    LoanFlow other;other.bind(6,other.roots(7));empty.merge(other);
    expect(empty.conflicts(7));expect(empty.conflicts(1));
    std::cout<<"loan flow tests passed\n";
}
