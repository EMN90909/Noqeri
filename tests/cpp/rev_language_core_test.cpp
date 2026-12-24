#include "noqeri/noqeri.hpp"
#include <algorithm>
#include <cassert>
#include "rev_test_support.hpp"
#include <iostream>

using namespace noe;

int main() {
    const std::string valid = R"(
        effect Clock {
            now() -> i64
        }

        function readClock() -> i64 uses Clock {
            return Clock.now()
        }
    )";
    const auto compiled = compileSource(valid);
    if(compiled.diagnostics.hasErrors()){
        for(const auto& diagnostic:compiled.diagnostics.items())
            std::cerr << diagnostic.code << ": " << diagnostic.message << "\n";
    }
    REV_CHECK(!compiled.diagnostics.hasErrors());

    const auto fn = std::find_if(compiled.nir.functions.begin(), compiled.nir.functions.end(),
        [](const NirFunction& candidate) { return candidate.name == "readClock"; });
    REV_CHECK(fn != compiled.nir.functions.end());
    REV_CHECK(fn->usesEffects.size() == 1 && fn->usesEffects.front() == "Clock");
    REV_CHECK(std::any_of(fn->code.begin(), fn->code.end(), [](const NirInstruction& instruction) {
        return instruction.op == NirOp::EffectCall && instruction.text == "Clock.now";
    }));

    const auto invalid = compileSource(R"(
        effect Clock { now() -> i64 }
        function readClock() -> i64 { return Clock.now() }
    )");
    REV_CHECK(invalid.diagnostics.hasErrors());
    REV_CHECK(std::any_of(invalid.diagnostics.items().begin(), invalid.diagnostics.items().end(),
        [](const Diagnostic& diagnostic) { return diagnostic.code == "NQR-R4003"; }));

    {
        std::string effectOptSource =
            "effect Sensor {\n"
            "    read() -> int\n"
            "}\n"
            "effect Relay {\n"
            "    set(v: int) -> int\n"
            "}\n"
            "function sample() -> int uses Sensor, Relay {\n"
            "    const first = Sensor.read()\n"
            "    const second = Sensor.read()\n"
            "    const unused = Relay.set(1)\n"
            "    return first + second\n"
            "}\n";
        noe::CompileOptions opts;
        opts.optimization = noe::OptimizationLevel::O3;
        auto optResult = noe::compileSource(effectOptSource, opts);
        if (optResult.diagnostics.hasErrors()) {
            std::cerr << "REV optimizer check failed to compile\n";
            return 1;
        }
        int sensorReads = 0;
        int relaySets = 0;
        for (const auto& fn : optResult.nir.functions) {
            if (fn.name != "sample") continue;
            for (const auto& ins : fn.code) {
                if (ins.op == noe::NirOp::EffectCall && ins.text == "Sensor.read") ++sensorReads;
                if (ins.op == noe::NirOp::EffectCall && ins.text == "Relay.set") ++relaySets;
            }
        }
        if (sensorReads != 2 || relaySets != 1) {
            std::cerr << "REV optimizer altered observable EffectCall count: sensorReads="
                      << sensorReads << " relaySets=" << relaySets << "\n";
            return 1;
        }
    }

    std::cout << "REV language core PASS\n";
    return 0;
}
