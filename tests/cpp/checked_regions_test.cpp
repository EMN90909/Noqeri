#include "checked_regions.hpp"
#include <cstdlib>
#include <iostream>
#include <limits>

static void expect(bool value) { if (!value) std::abort(); }
template<class F> static void rejects(F fn) {
    bool rejected=false;
    try { fn(); } catch (const std::runtime_error&) { rejected=true; }
    expect(rejected);
}
int main() {
    noe::detail::CheckedRegions regions;
    regions.add(100,16);
    regions.add(116,8);
    const auto firstId=regions.allocationId(100,1);
    const auto secondId=regions.allocationId(116,1);
    expect(firstId!=0 && secondId!=0 && firstId!=secondId);
    expect(regions.contains(100,16));
    expect(regions.contains(115,1));
    expect(regions.contains(116,8));
    expect(!regions.contains(115,2));
    expect(!regions.contains(99,1));
    expect(!regions.contains(124,1));
    expect(!regions.contains(100,0));
    expect(!regions.contains(0,1));
    expect(!regions.contains(101,std::numeric_limits<std::size_t>::max()));
    rejects([&]{regions.add(110,1);});
    rejects([&]{regions.add(90,11);});
    rejects([&]{regions.add(100,16);});
    rejects([&]{regions.add(0,1);});
    rejects([&]{regions.add(200,0);});
    rejects([&]{regions.add(std::numeric_limits<std::uintptr_t>::max(),2);});
    rejects([&]{regions.require(124,1);});
    { noe::detail::CheckedFrame outer(regions); outer.add(200,8);
      { noe::detail::CheckedFrame inner(regions); inner.add(300,8);
        expect(regions.contains(200,8)); expect(regions.contains(300,8)); }
      expect(!regions.contains(300,1)); expect(regions.contains(200,8));
      rejects([&]{outer.add(100,1);}); }
    expect(!regions.contains(200,1)); expect(regions.contains(100,16));
    regions.remove(100); expect(!regions.contains(100,1));
    regions.clear(); expect(!regions.contains(116,1));
    std::cout << "checked region tests passed\n";
}
