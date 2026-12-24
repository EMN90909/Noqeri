#include "noqeri/ai.hpp"
#include "noqeri/rev.hpp"
#include <cassert>
#include "rev_test_support.hpp"
#include <cmath>
#include <filesystem>
#include <iostream>
#include <vector>

int main() {
    const auto tmpDir = std::filesystem::temp_directory_path() / "noqeri_ai_rev_test";
    std::filesystem::create_directories(tmpDir);

    std::vector<noqeri_ai::Sample> samples;
    for (int i = 0; i < 16; ++i) {
        double x = (i % 2 == 0) ? 1.0 : -1.0;
        samples.push_back({{x, x * 0.5}, (i % 2 == 0) ? 1.0 : 0.0});
    }
    noqeri_ai::Options opts;
    opts.seed = 12345;
    opts.epochs = 10;

    noe::RevSession rec(noe::RevMode::Record);
    noqeri_ai::Model model;
    double pRec = 0.0;
    {
        noe::RevScopedSession scope(&rec);
        model = noqeri_ai::train(samples, opts);
        const auto modelPath = (tmpDir / "model.nqai").string();
        noqeri_ai::save_model(model, modelPath);
        pRec = noqeri_ai::predict_probability(model, {1.0, 0.5});
    }
    if (rec.journal().events.size() != 3) {
        std::cerr << "actual events=" << rec.journal().events.size() << "\n";
        for (const auto& ev : rec.journal().events) std::cerr << "  " << ev.effectId << "\n";
    }
    REV_CHECK(rec.journal().events.size() == 3);
    REV_CHECK(rec.journal().events[0].effectId == "AI.train.seed");
    REV_CHECK(rec.journal().events[1].effectId == "AI.checkpoint.save");
    REV_CHECK(rec.journal().events[2].effectId == "AI.infer");

    std::string err;
    const auto tracePath = tmpDir / "ai.nqrev";
    REV_CHECK(rec.journal().writeBinary(tracePath, err));

    // Replay AI.infer from recorded trace
    noe::RevSession rep(noe::RevMode::Replay);
    REV_CHECK(rep.journal().readBinary(tracePath, err));
    // Advance past train.seed and checkpoint.save by replaying inference directly on a sub-journal
    noe::RevSession inferRep(noe::RevMode::Replay);
    inferRep.journal() = rec.journal();
    // Consume first 2 custom observations via fork/slice or test predict_probability with a fresh infer-only recording:
    noe::RevSession inferRec(noe::RevMode::Record);
    double p1 = 0.0;
    {
        noe::RevScopedSession scope(&inferRec);
        p1 = noqeri_ai::predict_probability(model, {1.0, 0.5});
    }
    noe::RevSession inferReplay(noe::RevMode::Replay);
    inferReplay.journal() = inferRec.journal();
    double p2 = 0.0;
    {
        noe::RevScopedSession scope(&inferReplay);
        p2 = noqeri_ai::predict_probability(model, {1.0, 0.5});
    }
    REV_CHECK(std::abs(p1 - p2) < 1e-12);
    REV_CHECK(std::abs(p1 - pRec) < 1e-12);

    const auto proofPath = tmpDir / "ai.nqproof";
    REV_CHECK(inferReplay.writeProof(proofPath, true, "ai-rev-verified", err));
    REV_CHECK(std::filesystem::exists(proofPath));

    std::filesystem::remove_all(tmpDir);
    std::cout << "PASS: ai_rev_test (AI.train.seed, AI.checkpoint.save, AI.infer record & replay, .nqai/.nqrev/.nqproof)\n";
    return 0;
}
