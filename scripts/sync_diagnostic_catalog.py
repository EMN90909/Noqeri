#!/usr/bin/env python3
"""Synchronize Compiler/selfhost/diagnostic_catalog.noqeri and Include/noqeri/diagnostic_catalog.inc."""

from __future__ import annotations

import argparse
import json
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
CATALOG_NQ = ROOT / "Compiler" / "selfhost" / "diagnostic_catalog.noqeri"
CATALOG_INC = ROOT / "Include" / "noqeri" / "diagnostic_catalog.inc"

FALLBACK_TITLE = "diagnostic_code"
FALLBACK_MESSAGE = "See compiler output and Agent/diagnostics.json for code details."
FALLBACK_HELP = "Review the highlighted expression and the expected syntax/type; compare it with the matching example in Doc/LANGUAGE_REFERENCE.md."


def parse_catalog(text: str) -> list[dict[str, str]]:
    entries: list[dict[str, str]] = []
    seen: set[str] = set()
    for lineno, line in enumerate(text.splitlines(), 1):
        s = line.strip()
        if not s.startswith("// @diag "):
            continue
        payload = s[len("// @diag "):]
        obj = json.loads(payload)
        code = obj["id"]
        if code in seen:
            raise ValueError(f"Duplicate diagnostic ID in {CATALOG_NQ}:{lineno}: {code}")
        seen.add(code)
        for key in ("id", "severity", "phase", "title", "message", "help"):
            if key not in obj or not isinstance(obj[key], str) or not obj[key]:
                raise ValueError(f"Missing/empty field '{key}' for {code} at line {lineno}")
        entries.append(obj)
    if not entries:
        raise ValueError(f"No @diag entries found in {CATALOG_NQ}")
    return entries


def c_escape(s: str) -> str:
    out = ['"']
    for ch in s:
        if ch == "\\":
            out.append("\\\\")
        elif ch == '"':
            out.append('\\"')
        elif ch == "\n":
            out.append("\\n")
        elif ch == "\r":
            out.append("\\r")
        elif ch == "\t":
            out.append("\\t")
        else:
            out.append(ch)
    out.append('"')
    return "".join(out)


def render_inc(entries: list[dict[str, str]]) -> str:
    lines = [
        "// GENERATED FROM Compiler/selfhost/diagnostic_catalog.noqeri by scripts/sync_diagnostic_catalog.py.",
        "// Do not edit by hand; update Compiler/selfhost/diagnostic_catalog.noqeri and re-run the sync script.",
        "",
        "struct DiagnosticCatalogEntry {",
        "    std::string_view code;",
        "    std::string_view severity;",
        "    std::string_view phase;",
        "    std::string_view title;",
        "    std::string_view message;",
        "    std::string_view help;",
        "};",
        "",
        f"inline constexpr std::string_view kDiagnosticFallbackTitle = {c_escape(FALLBACK_TITLE)};",
        f"inline constexpr std::string_view kDiagnosticFallbackMessage = {c_escape(FALLBACK_MESSAGE)};",
        f"inline constexpr std::string_view kDiagnosticFallbackHelp = {c_escape(FALLBACK_HELP)};",
        "",
        "inline constexpr DiagnosticCatalogEntry kDiagnosticCatalog[] = {",
    ]
    for idx, e in enumerate(entries):
        comma = "," if idx + 1 < len(entries) else ""
        lines.append(
            "    {"
            f"{c_escape(e['id'])}, {c_escape(e['severity'])}, {c_escape(e['phase'])}, "
            f"{c_escape(e['title'])}, {c_escape(e['message'])}, {c_escape(e['help'])}"
            f"}}{comma}"
        )
    lines.extend([
        "};",
        "",
        "inline std::string normalizeDiagnosticCode(std::string code) {",
        "    if (code.rfind(\"NOE-\", 0) == 0 || code.rfind(\"RIC-\", 0) == 0) {",
        "        code.replace(0, 4, \"NQR-\");",
        "    }",
        "    return code;",
        "}",
        "",
        "inline const DiagnosticCatalogEntry* findDiagnosticCatalogEntry(std::string_view rawCode) {",
        "    std::string norm;",
        "    if (rawCode.rfind(\"NOE-\", 0) == 0 || rawCode.rfind(\"RIC-\", 0) == 0) {",
        "        norm = \"NQR-\";",
        "        norm.append(rawCode.substr(4));",
        "        rawCode = norm;",
        "    }",
        "    for (const auto& entry : kDiagnosticCatalog) {",
        "        if (entry.code == rawCode) return &entry;",
        "    }",
        "    return nullptr;",
        "}",
        "",
    ])
    return "\n".join(lines)


def render_noqeri_footer(entries: list[dict[str, str]]) -> str:
    blob_bytes: list[int] = []
    for e in entries:
        for field in (e["id"], e["severity"], e["phase"], e["title"], e["message"], e["help"]):
            blob_bytes.extend(field.encode("utf-8"))
            blob_bytes.append(0)
    # Chunk into lines of 16 u8s
    lines = [
        f"export function nqDiagCatalogCount(): usize {{ return {len(entries)} as usize }}",
        "",
        "export function nqDiagNormalizeCode(buf: []u8, n: usize): usize {",
        "    if n >= 4 as usize && ((buf[0] == 78 as u8 && buf[1] == 79 as u8 && buf[2] == 69 as u8) || (buf[0] == 82 as u8 && buf[1] == 73 as u8 && buf[2] == 67 as u8)) && buf[3] == 45 as u8 {",
        "        buf[0] = 78 as u8",
        "        buf[1] = 81 as u8",
        "        buf[2] = 82 as u8",
        "    }",
        "    return n",
        "}",
        "",
        "function nqDiagFillBlob(out: []u8): usize {",
    ]
    # Pack 8 bytes per u64 into out using little-endian unpacking? Even simpler: emit u8 assignments or a compact helper.
    # Actually, 62 entries * ~140 bytes = ~8.7 KB. Let's emit u64 chunks with nqDiagPutU64!
    lines = [
        f"export function nqDiagCatalogCount(): usize {{ return {len(entries)} as usize }}",
        f"export function nqDiagCatalogBlobLen(): usize {{ return {len(blob_bytes)} as usize }}",
        "",
        "export function nqDiagNormalizeCode(buf: []u8, n: usize): usize {",
        "    if n >= 4 as usize && ((buf[0] == 78 as u8 && buf[1] == 79 as u8 && buf[2] == 69 as u8) || (buf[0] == 82 as u8 && buf[1] == 73 as u8 && buf[2] == 67 as u8)) && buf[3] == 45 as u8 {",
        "        buf[0] = 78 as u8",
        "        buf[1] = 81 as u8",
        "        buf[2] = 82 as u8",
        "    }",
        "    return n",
        "}",
        "",
        "function nqDiagPut8(out: []u8, pos: *usize, val: u64, count: usize): void {",
        "    let v: u64 = val",
        "    let i: usize = 0 as usize",
        "    while i < count && pos[0] < len(out) {",
        "        out[pos[0]] = (v % 256 as u64) as u8",
        "        pos[0] = pos[0] + 1 as usize",
        "        v = v / 256 as u64",
        "        i = i + 1 as usize",
        "    }",
        "}",
        "",
        "export function nqDiagLoadBlob(out: []u8): usize {",
        "    let pos: usize = 0 as usize",
    ]
    for i in range(0, len(blob_bytes), 8):
        chunk = bytes(blob_bytes[i:i + 8])
        val = int.from_bytes(chunk, "little")
        lines.append(f"    nqDiagPut8(out, &pos, {val} as u64, {len(chunk)} as usize)")
    lines.extend([
        "    return pos",
        "}",
        "",
        "function nqDiagEqSlice(a: []u8, aOff: usize, aLen: usize, b: []u8): bool {",
        "    if aLen != len(b) { return false }",
        "    let i: usize = 0 as usize",
        "    while i < aLen {",
        "        if a[aOff + i] != b[i] { return false }",
        "        i = i + 1 as usize",
        "    }",
        "    return true",
        "}",
        "",
        "export function nqDiagLookup(blob: []u8, blobLen: usize, rawCode: []u8, outOffs: []usize, outLens: []usize): bool {",
        "    let norm: [u8; 64]",
        "    let nLen: usize = len(rawCode)",
        "    if nLen > 64 as usize { return false }",
        "    let ni: usize = 0 as usize",
        "    while ni < nLen {",
        "        norm[ni] = rawCode[ni]",
        "        ni = ni + 1 as usize",
        "    }",
        "    nqDiagNormalizeCode(slice(norm), nLen)",
        "    let pos: usize = 0 as usize",
        "    while pos < blobLen {",
        "        let fOffs: [usize; 6]",
        "        let fLens: [usize; 6]",
        "        let fi: usize = 0 as usize",
        "        while fi < 6 as usize && pos < blobLen {",
        "            fOffs[fi] = pos",
        "            while pos < blobLen && blob[pos] != 0 as u8 { pos = pos + 1 as usize }",
        "            fLens[fi] = pos - fOffs[fi]",
        "            if pos < blobLen { pos = pos + 1 as usize }",
        "            fi = fi + 1 as usize",
        "        }",
        "        if fi == 6 as usize && nqDiagEqSlice(blob, fOffs[0], fLens[0], slice(norm, nLen)) {",
        "            let k: usize = 0 as usize",
        "            while k < 6 as usize {",
        "                outOffs[k] = fOffs[k]",
        "                outLens[k] = fLens[k]",
        "                k = k + 1 as usize",
        "            }",
        "            return true",
        "        }",
        "    }",
        "    return false",
        "}",
        "",
    ])
    return "\n".join(lines)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()

    text = CATALOG_NQ.read_text(encoding="utf-8")
    entries = parse_catalog(text)
    marker = "// --- BEGIN GENERATED NOQERI CATALOG TABLE ---"
    if marker not in text:
        raise ValueError(f"Missing marker {marker!r} in {CATALOG_NQ}")
    header = text.split(marker, 1)[0]
    new_nq = header + marker + "\n" + render_noqeri_footer(entries)
    new_inc = render_inc(entries)

    if args.check:
        if CATALOG_NQ.read_text(encoding="utf-8") != new_nq:
            print(f"OUT OF SYNC: {CATALOG_NQ}", file=sys.stderr)
            return 1
        if not CATALOG_INC.exists() or CATALOG_INC.read_text(encoding="utf-8") != new_inc:
            print(f"OUT OF SYNC: {CATALOG_INC}", file=sys.stderr)
            return 1
        print(f"diagnostic catalog sync OK ({len(entries)} entries)")
        return 0

    CATALOG_NQ.write_text(new_nq, encoding="utf-8")
    CATALOG_INC.write_text(new_inc, encoding="utf-8")
    print(f"Synced {len(entries)} diagnostic entries -> {CATALOG_NQ.name} & {CATALOG_INC.name}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
