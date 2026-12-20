#include "noqeri/noqeri.hpp"
#include <cassert>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <thread>
#include <vector>

using namespace noe;

int main() {
    constexpr std::size_t kEvents = 10000;
    const std::filesystem::path tmpPath = std::filesystem::temp_directory_path() / "noqeri_rev_stress_10k.nqrev";
    std::string err;

    // 1. Record 10,000 events
    const auto t0 = std::chrono::steady_clock::now();
    RevSession rec(RevMode::Record);
    for (std::size_t i = 0; i < kEvents; ++i) {
        auto v = rec.interceptEffect(
            "Clock.clockMillis",
            "stress:loop",
            {NirValue(static_cast<std::int64_t>(i))},
            [&](std::string&) -> std::optional<NirValue> {
                return NirValue(static_cast<std::int64_t>(i * 7 + 42));
            },
            err);
        assert(v.has_value());
    }
    const auto t1 = std::chrono::steady_clock::now();

    // 2. Write & Read binary .nqrev + SHA-256 chain integrity verification
    assert(rec.journal().writeBinary(tmpPath, err));
    RevJournal loaded;
    assert(loaded.readBinary(tmpPath, err));
    assert(loaded.events.size() == kEvents);
    const auto t2 = std::chrono::steady_clock::now();

    // 3. Replay 10,000 events without calling liveFn
    RevSession rep(RevMode::Replay);
    rep.journal() = loaded;
    std::size_t liveCalls = 0;
    for (std::size_t i = 0; i < kEvents; ++i) {
        auto v = rep.interceptEffect(
            "Clock.clockMillis",
            "stress:loop",
            {NirValue(static_cast<std::int64_t>(i))},
            [&](std::string&) -> std::optional<NirValue> {
                ++liveCalls;
                return NirValue(std::int64_t{-1});
            },
            err);
        assert(v.has_value());
        assert(std::get<std::int64_t>(*v) == static_cast<std::int64_t>(i * 7 + 42));
    }
    assert(liveCalls == 0);
    assert(rep.replayExhausted());
    const auto t3 = std::chrono::steady_clock::now();

    // 4. Multi-threaded concurrent tenant isolation stress (4 threads x 1,000 events)
    std::vector<std::thread> threads;
    for (int tid = 0; tid < 4; ++tid) {
        threads.emplace_back([tid]() {
            RevSession s(RevMode::Record);
            s.setTenantId("tenant-" + std::to_string(tid));
            RevScopedSession scope(&s);
            std::string tErr;
            for (int j = 0; j < 1000; ++j) {
                auto v = s.interceptEffect("Random.randInt", "mt", {NirValue(std::int64_t(j))},
                    [&](std::string&) { return std::optional<NirValue>(NirValue(std::int64_t(j + tid))); }, tErr);
                assert(v.has_value());
            }
            assert(s.journal().events.size() == 1000);
            assert(s.journal().verifyIntegrity(tErr));
        });
    }
    for (auto& th : threads) th.join();
    const auto t4 = std::chrono::steady_clock::now();

    std::filesystem::remove(tmpPath);

    auto ms = [](auto a, auto b) {
        return std::chrono::duration_cast<std::chrono::milliseconds>(b - a).count();
    };
    std::cout << "PASS: rev_stress_test (10k record=" << ms(t0, t1) << "ms, "
              << "binary write+read+verify=" << ms(t1, t2) << "ms, "
              << "10k replay=" << ms(t2, t3) << "ms, "
              << "4x1k concurrent=" << ms(t3, t4) << "ms)\n";
    return 0;
}
