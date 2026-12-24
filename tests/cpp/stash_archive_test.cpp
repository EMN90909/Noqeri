#include "noe.hpp"
#include "targets.hpp"
#include "stash_archive.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

bool requireCond(bool ok, const char* msg) {
    if (!ok) {
        std::cerr << "stash_archive_test FAILED: " << msg << "\n";
        return false;
    }
    return true;
}

} // namespace

int main() {
    namespace fs = std::filesystem;

    noqeri_stash::StashManifest manifest;
    manifest.name = "demo/mathpkg";
    manifest.version = "1.2.0";
    manifest.languageVersion = "0.1.5.5";
    manifest.abiVersion = 2;
    manifest.entry = "src/main.noqeri";
    manifest.exports = {"src/main.noqeri", "src/helper.noqeri"};

    const std::string helperSrc =
        "export function addMul(a: int, b: int): int {\n"
        "    return a * 3 + b\n"
        "}\n";
    const std::string mainSrc =
        "import \"./helper.noqeri\"\n"
        "export function compute(): int {\n"
        "    return addMul(7, 5)\n"
        "}\n"
        "print(compute())\n";

    const std::vector<std::pair<std::string, std::string>> files = {
        {"src/helper.noqeri", helperSrc},
        {"src/main.noqeri", mainSrc},
    };

    const std::string validBytes = noqeri_stash::buildStashArchive(manifest, files);

    // 1. In-memory verify & findEntry
    noqeri_stash::StashArchive archive;
    std::string err;
    if (!requireCond(noqeri_stash::loadStashArchiveFromBytes(validBytes, archive, err),
                     ("valid archive bytes should load: " + err).c_str()))
        return 1;
    if (!requireCond(archive.manifest.name == "demo/mathpkg" &&
                         archive.manifest.abiVersion == 2 &&
                         archive.findEntry("src/helper.noqeri") != nullptr &&
                         archive.findEntry("src/main.noqeri") != nullptr,
                     "loaded archive manifest and entries match"))
        return 1;

    // 2. ModuleGraph in-memory load & both backends (LLVM AOT + Direct Native)
    {
        noe::ModuleGraph graph;
        noe::Diagnostics diag;
        if (!requireCond(graph.loadStashBuffer("virtual/mathpkg.stash", validBytes, diag) && !diag.hasErrors(),
                         "ModuleGraph::loadStashBuffer succeeds on valid .stash"))
            return 1;
        noe::Program merged = graph.mergedProgram();
        noe::CompileOptions opts;
        opts.optimization = noe::OptimizationLevel::O3;
        auto compiled = noe::compileProgram(merged, diag, opts);
        if (!requireCond(!compiled.diagnostics.hasErrors() && !diag.hasErrors(),
                         "compileProgram on .stash mergedProgram succeeds"))
            return 1;

        const fs::path tmpOut = fs::temp_directory_path() / "noqeri_stash_test_out";
        fs::create_directories(tmpOut);
        const fs::path cOut = tmpOut / "mathpkg.c";
        const fs::path asmOut = tmpOut / "mathpkg.s";
        if (!requireCond(noe::PortableCBackend{}.emitSource(compiled.nir, cOut, diag) && !diag.hasErrors(),
                         "PortableCBackend emits C for .stash module"))
            return 1;
        if (!requireCond(noe::NativeBackend{}.emitAssembly(compiled.nir, asmOut, diag) && !diag.hasErrors(),
                         "NativeBackend emits x86-64 asm for .stash module"))
            return 1;
        fs::remove_all(tmpOut);
    }

    // 3. Disk .stash archive import resolution via ModuleGraph + symlink rejection
    {
        const fs::path workDir = fs::temp_directory_path() / "noqeri_stash_disk_test";
        fs::remove_all(workDir);
        fs::create_directories(workDir / "stashes");
        const fs::path stashFile = workDir / "stashes" / "mathpkg.stash";
        {
            std::ofstream out(stashFile, std::ios::binary | std::ios::trunc);
            out.write(validBytes.data(), static_cast<std::streamsize>(validBytes.size()));
        }
        const fs::path appFile = workDir / "app.noqeri";
        {
            std::ofstream out(appFile, std::ios::trunc);
            out << "import \"mathpkg\"\nprint(compute())\n";
        }
        noe::ModuleGraph graph;
        noe::Diagnostics diag;
        if (!requireCond(graph.load(appFile, diag) && !diag.hasErrors(),
                         "ModuleGraph resolves .stash module from project stashes directory"))
            return 1;
        noe::CompileOptions opts;
        opts.optimization = noe::OptimizationLevel::O3;
        auto compiled = noe::compileProgram(graph.mergedProgram(), diag, opts);
        if (!requireCond(!compiled.diagnostics.hasErrors() && !diag.hasErrors(),
                         "imported .stash module compiles to NIR"))
            return 1;

#if !defined(_WIN32)
        const fs::path linkPath = workDir / "stashes" / "link.stash";
        std::error_code ec;
        fs::create_symlink(stashFile, linkPath, ec);
        if (!ec) {
            noqeri_stash::StashArchive symArc;
            std::string symErr;
            if (!requireCond(!noqeri_stash::loadStashArchiveFromFile(linkPath, symArc, symErr),
                             "symlink .stash path must be rejected"))
                return 1;
        }
#endif
        fs::remove_all(workDir);
    }

    // 4. Tampered byte MUST fail verification and ModuleGraph load
    {
        std::string tampered = validBytes;
        tampered[tampered.size() - 5] ^= static_cast<char>(0x01);
        noqeri_stash::StashArchive badArc;
        std::string badErr;
        if (!requireCond(!noqeri_stash::loadStashArchiveFromBytes(tampered, badArc, badErr),
                         "tampered payload byte must fail loadStashArchiveFromBytes"))
            return 1;

        noe::ModuleGraph badGraph;
        noe::Diagnostics badDiag;
        if (!requireCond(!badGraph.loadStashBuffer("tampered.stash", tampered, badDiag) && badDiag.hasErrors(),
                         "tampered .stash buffer must fail ModuleGraph with diagnostics"))
            return 1;
    }

    // 5. Bad magic MUST fail immediately
    {
        std::string badMagic = validBytes;
        badMagic[0] = 'X';
        noqeri_stash::StashArchive badArc;
        std::string badErr;
        if (!requireCond(!noqeri_stash::loadStashArchiveFromBytes(badMagic, badArc, badErr),
                         "bad magic header must fail"))
            return 1;
    }

    // 6. Wrong ABI / language version gate MUST fail
    {
        auto wrongAbi = manifest;
        wrongAbi.abiVersion = 1;
        const std::string wrongAbiBytes = noqeri_stash::buildStashArchive(wrongAbi, files);
        noqeri_stash::StashArchive badArc;
        std::string badErr;
        if (!requireCond(!noqeri_stash::loadStashArchiveFromBytes(wrongAbiBytes, badArc, badErr),
                         "ABI v1 archive must fail ABI v2 gate"))
            return 1;

        auto wrongLang = manifest;
        wrongLang.languageVersion = "0.1.4";
        const std::string wrongLangBytes = noqeri_stash::buildStashArchive(wrongLang, files);
        if (!requireCond(!noqeri_stash::loadStashArchiveFromBytes(wrongLangBytes, badArc, badErr),
                         "0.1.4 language version archive must fail 0.1.5 gate"))
            return 1;
    }

    // 7. Unsafe paths (.., leading /, drive prefix) MUST be rejected
    {
        for (const char* unsafePath : {"../escape.noqeri", "/abs/path.noqeri", "C:drive.noqeri", "a\\b.noqeri"}) {
            bool threw = false;
            try {
                noqeri_stash::buildStashArchive(manifest, {{unsafePath, "let x = 1\n"}});
            } catch (const std::exception&) {
                threw = true;
            }
            if (!requireCond(threw, "unsafe entry path must be rejected"))
                return 1;
        }
    }

    // 8. Transitive .stash DAG (A -> B) + both backends + offline noqeri.lock SHA-256 verification
    {
        const fs::path dagDir = fs::temp_directory_path() / "noqeri_stash_dag_test";
        fs::remove_all(dagDir);
        fs::create_directories(dagDir / "stashes");

        noqeri_stash::StashManifest mB;
        mB.name = "demo/basepkg";
        mB.version = "1.0.0";
        mB.entry = "src/base.noqeri";
        mB.exports = {"src/base.noqeri"};
        const std::string bytesB = noqeri_stash::buildStashArchive(mB, {
            {"src/base.noqeri", "export function baseTriple(x: int): int { return x * 3 }\n"}
        });
        {
            std::ofstream out(dagDir / "stashes" / "demo-basepkg-1.0.0.stash", std::ios::binary | std::ios::trunc);
            out.write(bytesB.data(), static_cast<std::streamsize>(bytesB.size()));
        }
        noqeri_stash::StashArchive arcB;
        std::string errB;
        if (!requireCond(noqeri_stash::loadStashArchiveFromBytes(bytesB, arcB, errB) && arcB.archiveSha256Hex.size() == 64,
                         "basepkg archive exposes 64-char sha256 digest"))
            return 1;

        noqeri_stash::StashManifest mA;
        mA.name = "demo/toppkg";
        mA.version = "1.2.0";
        mA.entry = "src/top.noqeri";
        mA.exports = {"src/top.noqeri"};
        mA.dependencies = {{"demo/basepkg", "1.0.0", arcB.archiveSha256Hex}};
        const std::string bytesA = noqeri_stash::buildStashArchive(mA, {
            {"src/top.noqeri", "import \"demo/basepkg\"\nexport function topCalc(x: int): int { return baseTriple(x) + 11 }\n"}
        });
        {
            std::ofstream out(dagDir / "stashes" / "demo-toppkg-1.2.0.stash", std::ios::binary | std::ios::trunc);
            out.write(bytesA.data(), static_cast<std::streamsize>(bytesA.size()));
        }
        noqeri_stash::StashArchive arcA;
        std::string errA;
        if (!requireCond(noqeri_stash::loadStashArchiveFromBytes(bytesA, arcA, errA),
                         "toppkg archive loads with dependency metadata"))
            return 1;

        {
            std::ofstream lf(dagDir / "noqeri.lock", std::ios::trunc);
            lf << "noqeri-lock 3\n"
               << "package basepkg demo/basepkg 1.0.0 sha256:" << arcB.archiveSha256Hex << " src/base.noqeri\n"
               << "package toppkg demo/toppkg 1.2.0 sha256:" << arcA.archiveSha256Hex << " src/top.noqeri\n";
        }
        const fs::path appPath = dagDir / "main.noqeri";
        {
            std::ofstream out(appPath, std::ios::trunc);
            out << "import \"demo/toppkg\"\nprint(topCalc(9))\n";
        }

        noe::ModuleGraph dagGraph;
        noe::Diagnostics dagDiag;
        if (!requireCond(dagGraph.load(appPath, dagDiag) && !dagDiag.hasErrors(),
                         "transitive .stash DAG loads offline with pinned noqeri.lock digests"))
            return 1;
        noe::CompileOptions opts;
        opts.optimization = noe::OptimizationLevel::O3;
        auto compiled = noe::compileProgram(dagGraph.mergedProgram(), dagDiag, opts);
        if (!requireCond(!compiled.diagnostics.hasErrors() && !dagDiag.hasErrors(),
                         "transitive .stash DAG compiles cleanly to NIR"))
            return 1;
        const fs::path cOut = dagDir / "dag.c";
        const fs::path sOut = dagDir / "dag.s";
        if (!requireCond(noe::PortableCBackend{}.emitSource(compiled.nir, cOut, dagDiag) && !dagDiag.hasErrors(),
                         "LLVM/PortableCBackend compiles transitive .stash DAG"))
            return 1;
        if (!requireCond(noe::NativeBackend{}.emitAssembly(compiled.nir, sOut, dagDiag) && !dagDiag.hasErrors(),
                         "Direct NativeBackend compiles transitive .stash DAG"))
            return 1;

        // Corrupt lockfile SHA-256 pin -> MUST reject offline load
        {
            std::ofstream lf(dagDir / "noqeri.lock", std::ios::trunc);
            lf << "noqeri-lock 3\n"
               << "package basepkg demo/basepkg 1.0.0 sha256:" << std::string(64, '0') << " src/base.noqeri\n";
        }
        noe::ModuleGraph badPinGraph;
        noe::Diagnostics badPinDiag;
        if (!requireCond(!badPinGraph.load(appPath, badPinDiag) && badPinDiag.hasErrors(),
                         "lockfile SHA-256 mismatch must fail ModuleGraph load"))
            return 1;

        fs::remove_all(dagDir);
    }

    // 9. Circular .stash dependency MUST fail with diagnostic
    {
        noqeri_stash::StashManifest mX;
        mX.name = "demo/cyclex";
        mX.version = "1.0.0";
        mX.entry = "src/x.noqeri";
        mX.dependencies = {{"demo/cycley", "1.0.0", ""}};
        noqeri_stash::StashManifest mY;
        mY.name = "demo/cycley";
        mY.version = "1.0.0";
        mY.entry = "src/y.noqeri";
        mY.dependencies = {{"demo/cyclex", "1.0.0", ""}};

        noe::ModuleGraph cycGraph;
        cycGraph.addStashOverlayBuffer("virtual/demo-cyclex-1.0.0.stash",
            noqeri_stash::buildStashArchive(mX, {{"src/x.noqeri", "export function fx(): int { return 1 }\n"}}));
        cycGraph.addStashOverlayBuffer("virtual/demo-cycley-1.0.0.stash",
            noqeri_stash::buildStashArchive(mY, {{"src/y.noqeri", "export function fy(): int { return 2 }\n"}}));
        noe::Diagnostics cycDiag;
        if (!requireCond(!cycGraph.loadStashBuffer("virtual/demo-cyclex-1.0.0.stash",
                noqeri_stash::buildStashArchive(mX, {{"src/x.noqeri", "export function fx(): int { return 1 }\n"}}),
                cycDiag) && cycDiag.hasErrors(),
                         "circular .stash dependency must fail with diagnostics"))
            return 1;
    }

    // 10. Version conflict in transitive .stash DAG MUST fail with diagnostic
    {
        noqeri_stash::StashManifest mS1{"demo/shared", "1.0.0", "0.1.5.5", 2, "src/s.noqeri", {}, {}};
        noqeri_stash::StashManifest mS2{"demo/shared", "2.0.0", "0.1.5.5", 2, "src/s.noqeri", {}, {}};
        noqeri_stash::StashManifest mLeft{"demo/left", "1.0.0", "0.1.5.5", 2, "src/l.noqeri", {}, {{"demo/shared", "1.0.0", ""}}};
        noqeri_stash::StashManifest mRight{"demo/right", "1.0.0", "0.1.5.5", 2, "src/r.noqeri", {}, {{"demo/shared", "2.0.0", ""}}};
        noqeri_stash::StashManifest mRoot{"demo/root", "1.0.0", "0.1.5.5", 2, "src/root.noqeri", {}, {{"demo/left", "1.0.0", ""}, {"demo/right", "1.0.0", ""}}};

        noe::ModuleGraph confGraph;
        confGraph.addStashOverlayBuffer("v/demo-shared-1.0.0.stash",
            noqeri_stash::buildStashArchive(mS1, {{"src/s.noqeri", "export function s(): int { return 1 }\n"}}));
        confGraph.addStashOverlayBuffer("v/demo-shared-2.0.0.stash",
            noqeri_stash::buildStashArchive(mS2, {{"src/s.noqeri", "export function s(): int { return 2 }\n"}}));
        confGraph.addStashOverlayBuffer("v/demo-left-1.0.0.stash",
            noqeri_stash::buildStashArchive(mLeft, {{"src/l.noqeri", "export function l(): int { return 1 }\n"}}));
        confGraph.addStashOverlayBuffer("v/demo-right-1.0.0.stash",
            noqeri_stash::buildStashArchive(mRight, {{"src/r.noqeri", "export function r(): int { return 2 }\n"}}));
        noe::Diagnostics confDiag;
        if (!requireCond(!confGraph.loadStashBuffer("v/demo-root-1.0.0.stash",
                noqeri_stash::buildStashArchive(mRoot, {{"src/root.noqeri", "export function rootFn(): int { return 3 }\n"}}),
                confDiag) && confDiag.hasErrors(),
                         "conflicting .stash versions must fail with diagnostics"))
            return 1;
    }

    return 0;
}
