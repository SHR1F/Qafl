#!/usr/bin/env python3
"""Qafl i18n audit and multi-language .ts catalog synchronization tool.

Zero external dependencies (Python 3 standard library only; does not require
Qt6 lupdate / Qt6Qml.dll).

Usage:
    python scripts/i18n_audit.py
    python scripts/i18n_audit.py --check-qm ../build-v2
    python scripts/i18n_audit.py --sync-ts [--dry-run]
"""

from __future__ import annotations

import argparse
import glob
import os
import re
import struct
import sys
import xml.etree.ElementTree as ET
from pathlib import Path
from xml.sax.saxutils import escape


REPO_ROOT = Path(__file__).resolve().parents[1]
TRANSLATIONS_DIR = REPO_ROOT / "share" / "translations"
AR_CATALOG = TRANSLATIONS_DIR / "keepassxc_ar.ts"
EN_CATALOG = TRANSLATIONS_DIR / "keepassxc_en.ts"

QAFL_SOURCE_GLOBS = (
    "src/gui/styles/qafl/*.cpp",
    "src/gui/styles/qafl/*.h",
    "src/gui/qafl/*/*.cpp",
    "src/gui/qafl/*/*.h",
    "src/cloud/*.cpp",
    "src/cloud/*.h",
    "src/core/Translator.cpp",
)

# Files outside src/gui/styles/qafl/ and src/gui/qafl/ whose %n plural keys should also exist in keepassxc_en.ts.
EXTRA_PLURAL_FILES = (
    "src/gui/DatabaseWidget.cpp",
)

QM_MAGIC = b"\x3c\xb8\x64\x18\xca\xef\x9c\x95\xcd\x21\x1c\xbf\x60\xa1\xbd\xdd"


def strip_cpp_comments(source: str) -> str:
    """Replace C/C++ comments with spaces/newlines while preserving line numbers and string literals."""
    out: list[str] = []
    i = 0
    n = len(source)
    in_str = False
    in_chr = False
    esc = False
    while i < n:
        c = source[i]
        if in_str:
            out.append(c)
            if esc:
                esc = False
            elif c == "\\":
                esc = True
            elif c == '"':
                in_str = False
            i += 1
        elif in_chr:
            out.append(c)
            if esc:
                esc = False
            elif c == "\\":
                esc = True
            elif c == "'":
                in_chr = False
            i += 1
        else:
            if c == '"':
                in_str = True
                out.append(c)
                i += 1
            elif c == "'":
                in_chr = True
                out.append(c)
                i += 1
            elif c == "/" and i + 1 < n and source[i + 1] == "/":
                while i < n and source[i] != "\n":
                    out.append(" ")
                    i += 1
            elif c == "/" and i + 1 < n and source[i + 1] == "*":
                out.append("  ")
                i += 2
                while i < n and not (source[i] == "*" and i + 1 < n and source[i + 1] == "/"):
                    out.append("\n" if source[i] == "\n" else " ")
                    i += 1
                if i < n:
                    out.append("  ")
                    i += 2
            else:
                out.append(c)
                i += 1
    return "".join(out)


def unescape_cpp_literal(expr: str) -> str | None:
    """Decode one or more adjacent C++ string literals inside expr."""
    # Reject expressions that clearly concatenate runtime variables with +.
    stripped = expr.strip()
    if not stripped or not re.match(r'^(?:QStringLiteral|QLatin1String|u8|u|U|L)?\s*\(?\s*"', stripped):
        # Also allow multiline string literals starting with a quote after whitespace
        if not stripped.startswith('"'):
            return None
    parts = re.findall(r'(?:u8|u|U|L)?"((?:\\.|[^"\\])*)"', stripped)
    if not parts:
        return None
    # Verify nothing non-whitespace/non-wrapper sits between string tokens.
    remainder = re.sub(r'(?:u8|u|U|L)?"(?:\\.|[^"\\])*"', "", stripped)
    if remainder.strip():
        return None
    joined = "".join(parts)

    def _repl(match: re.Match[str]) -> str:
        ch = match.group(1)
        if ch == "n":
            return "\n"
        if ch == "t":
            return "\t"
        if ch == "r":
            return "\r"
        if ch == '"':
            return '"'
        if ch == "\\":
            return "\\"
        if ch.startswith("u"):
            return chr(int(ch[1:], 16))
        if ch.startswith("x"):
            return chr(int(ch[1:], 16))
        return ch

    return re.sub(r"\\(u[0-9a-fA-F]{4}|x[0-9a-fA-F]{2}|.)", _repl, joined)


def split_top_level_args(arg_str: str) -> list[str]:
    args: list[str] = []
    cur: list[str] = []
    depth = 0
    in_str = False
    esc = False
    for c in arg_str:
        if in_str:
            cur.append(c)
            if esc:
                esc = False
            elif c == "\\":
                esc = True
            elif c == '"':
                in_str = False
        else:
            if c == '"':
                in_str = True
                cur.append(c)
            elif c in "([{":
                depth += 1
                cur.append(c)
            elif c in ")]}":
                depth -= 1
                cur.append(c)
            elif c == "," and depth == 0:
                args.append("".join(cur).strip())
                cur = []
            else:
                cur.append(c)
    if cur:
        args.append("".join(cur).strip())
    return args


def _detect_namespace_and_qobjects(header_or_src: str) -> list[tuple[int, str, str]]:
    """Return list of (line, short_class_name, qualified_context) for Q_OBJECT classes."""
    results: list[tuple[int, str, str]] = []
    ns_matches = list(re.finditer(r"\bnamespace\s+([A-Za-z0-9_:]+)\s*\{", header_or_src))
    for m in re.finditer(r"\b(?:class|struct)\s+(?:[A-Z0-9_]+\s+)?([A-Za-z0-9_]+)\s*(?:final\s*)?(?::[^{;]+)?\{", header_or_src):
        cls_name = m.group(1)
        # Scan only up to the matching closing brace of this class/struct body.
        i = m.end()
        depth = 1
        limit = min(len(header_or_src), m.end() + 4000)
        while i < limit and depth > 0:
            ch = header_or_src[i]
            if ch == "{":
                depth += 1
            elif ch == "}":
                depth -= 1
            i += 1
        body = header_or_src[m.end() : i]
        if re.search(r"\bQ_OBJECT\b", body):
            # Find enclosing namespace(s) still open at m.start()
            ns_parts: list[str] = []
            for nm in ns_matches:
                if nm.start() < m.start():
                    seg = header_or_src[nm.end() : m.start()]
                    bal = 1
                    still_open = True
                    for ch in seg:
                        if ch == "{":
                            bal += 1
                        elif ch == "}":
                            bal -= 1
                            if bal == 0:
                                still_open = False
                                break
                    if still_open:
                        ns_parts.append(nm.group(1))
            qualified = "::".join(ns_parts + [cls_name]) if ns_parts else cls_name
            line = header_or_src.count("\n", 0, m.start()) + 1
            results.append((line, cls_name, qualified))
    return results


def extract_translation_calls(file_paths: list[Path]) -> list[dict]:
    """Extract all literal translation calls with resolved Qt contexts."""
    # Pre-scan headers for Q_OBJECT classes so .cpp files know their qualified class context.
    header_classes: dict[str, str] = {}
    file_default_qobject: dict[str, str] = {}
    for p in file_paths:
        if p.suffix == ".h":
            txt = strip_cpp_comments(p.read_text(encoding="utf-8", errors="replace"))
            qobjs = _detect_namespace_and_qobjects(txt)
            for _, short, qualified in qobjs:
                header_classes[short] = qualified
            if qobjs:
                file_default_qobject[p.stem] = qobjs[0][2]

    calls: list[dict] = []
    call_patterns = (
        (r"QCoreApplication::translate\s*\(", "QCA::translate"),
        (r"QT_TRANSLATE_NOOP\s*\(", "QT_TRANSLATE_NOOP"),
        (r"RADAR_TEXT\s*\(", "RADAR_TEXT"),
        (r"(?<![A-Za-z0-9_])([A-Za-z0-9_:]+::)?tr\s*\(", "tr"),
    )

    for path in file_paths:
        raw = path.read_text(encoding="utf-8", errors="replace")
        txt = strip_cpp_comments(raw)
        rel = path.relative_to(REPO_ROOT).as_posix()

        # Map Q_DECLARE_TR_FUNCTIONS(Context) to enclosing type name and line position.
        tr_type_map: dict[str, str] = {}
        tr_sections: list[tuple[int, str]] = []
        for m in re.finditer(r"Q_DECLARE_TR_FUNCTIONS\s*\(\s*([^)]+)\s*\)", txt):
            ctx_name = m.group(1).strip()
            line_no = txt.count("\n", 0, m.start()) + 1
            tr_sections.append((line_no, ctx_name))
            before = txt[max(0, m.start() - 180) : m.start()]
            cm = re.findall(r"(?:struct|class)\s+([A-Za-z0-9_]+)", before)
            if cm:
                tr_type_map[cm[-1]] = ctx_name

        # Detect any Q_OBJECT classes defined directly in this file.
        local_qobjs = _detect_namespace_and_qobjects(txt)
        for _, short, qualified in local_qobjs:
            header_classes.setdefault(short, qualified)

        # Detect enclosing namespace for unqualified tr() resolution.
        file_namespaces = [
            m.group(1)
            for m in re.finditer(r"\bnamespace\s+([A-Za-z0-9_:]+)\s*\{", txt)
            if m.group(1)
        ]

        for pat, kind in call_patterns:
            for m in re.finditer(pat, txt):
                before = txt[max(0, m.start() - 40) : m.start()]
                if kind == "tr" and re.search(r"(?:QString|auto|static|inline|virtual)\s+$", before):
                    continue
                if kind == "RADAR_TEXT" and "#define" in before:
                    continue

                line_no = txt.count("\n", 0, m.start()) + 1
                start = m.end()
                depth = 1
                i = start
                in_str = False
                esc = False
                while i < len(txt) and depth > 0:
                    c = txt[i]
                    if in_str:
                        if esc:
                            esc = False
                        elif c == "\\":
                            esc = True
                        elif c == '"':
                            in_str = False
                    else:
                        if c == '"':
                            in_str = True
                        elif c == "(":
                            depth += 1
                        elif c == ")":
                            depth -= 1
                    i += 1
                args = split_top_level_args(txt[start : i - 1])

                ctx: str | None = None
                src: str | None = None
                has_n = False

                if kind == "QCA::translate" and len(args) >= 2:
                    ctx = unescape_cpp_literal(args[0])
                    src = unescape_cpp_literal(args[1])
                    has_n = len(args) >= 4
                elif kind == "QT_TRANSLATE_NOOP" and len(args) >= 2:
                    ctx = unescape_cpp_literal(args[0])
                    src = unescape_cpp_literal(args[1])
                elif kind == "RADAR_TEXT" and len(args) >= 1:
                    ctx = "Qafl::Watchtower"
                    src = unescape_cpp_literal(args[0])
                elif kind == "tr" and len(args) >= 1:
                    prefix = (m.group(1) or "").rstrip(":")
                    src = unescape_cpp_literal(args[0])
                    has_n = len(args) >= 3
                    if prefix:
                        if prefix in tr_type_map:
                            ctx = tr_type_map[prefix]
                        elif prefix in header_classes:
                            ctx = header_classes[prefix]
                        else:
                            ctx = prefix
                    else:
                        # Unqualified tr(): pick the most recent preceding Q_DECLARE_TR_FUNCTIONS,
                        # or the file's Q_OBJECT class, or fallback to stem.
                        preceding = [c for sl, c in tr_sections if sl <= line_no]
                        if preceding:
                            ctx = preceding[-1]
                        elif path.stem in file_default_qobject:
                            ctx = file_default_qobject[path.stem]
                        elif any(path.stem.startswith(stem) for stem in file_default_qobject):
                            # QaflCommandPaletteLifecycle.cpp holds more of the class in QaflCommandPalette.h.
                            longest = max((s for s in file_default_qobject if path.stem.startswith(s)), key=len)
                            ctx = file_default_qobject[longest]
                        elif local_qobjs:
                            ctx = local_qobjs[-1][2]
                        elif file_namespaces:
                            ctx = file_namespaces[0]
                        else:
                            ctx = path.stem

                if ctx is None or src is None:
                    continue

                calls.append(
                    {
                        "file": rel,
                        "line": line_no,
                        "kind": kind,
                        "context": ctx,
                        "source": src,
                        "has_n": has_n,
                    }
                )
    return calls


def load_ts(path: Path) -> dict:
    raw = path.read_bytes()
    has_bom = raw.startswith(b"\xef\xbb\xbf")
    root = ET.fromstring(raw.decode("utf-8-sig"))

    ctx_counts: dict[str, int] = {}
    dup_messages: list[tuple[str, str, str]] = []
    messages: dict[tuple[str, str], dict] = {}
    exact_keys: set[tuple[str, str, str]] = set()
    by_source: dict[str, list[str]] = {}

    for ctx in root.findall("context"):
        cname = ctx.findtext("name") or ""
        ctx_counts[cname] = ctx_counts.get(cname, 0) + 1
        for msg in ctx.findall("message"):
            src = msg.findtext("source") or ""
            comment = msg.findtext("comment") or ""
            trans = msg.find("translation")
            ttype = trans.get("type", "") if trans is not None else ""
            if ttype in ("obsolete", "vanished"):
                continue
            numerus = msg.get("numerus") == "yes"
            if numerus and trans is not None:
                forms = [nf.text or "" for nf in trans.findall("numerusform")]
                empty = (len(forms) == 0) or any(not f.strip() for f in forms)
            else:
                forms = [(trans.text or "") if trans is not None else ""]
                empty = not forms[0].strip()

            exact = (cname, src, comment)
            if exact in exact_keys:
                dup_messages.append(exact)
            exact_keys.add(exact)

            # Store primary entry (prefer uncommented entry if both exist).
            key = (cname, src)
            if key not in messages or not comment:
                messages[key] = {
                    "type": ttype,
                    "numerus": numerus,
                    "forms": forms,
                    "empty": empty,
                    "comment": comment,
                }
            by_source.setdefault(src, [])
            if cname not in by_source[src]:
                by_source[src].append(cname)

    return {
        "has_bom": has_bom,
        "ctx_counts": ctx_counts,
        "dup_contexts": {k: v for k, v in ctx_counts.items() if v > 1},
        "dup_messages": dup_messages,
        "messages": messages,
        "by_source": by_source,
    }


def load_qm(path: Path) -> dict[tuple[str, str], list[str]]:
    data = path.read_bytes()
    if data[:16] != QM_MAGIC:
        raise ValueError(f"Invalid Qt .qm magic header in {path}")
    pos = 16
    sections: dict[int, bytes] = {}
    while pos + 5 <= len(data):
        tag = data[pos]
        slen = struct.unpack(">I", data[pos + 1 : pos + 5])[0]
        sections[tag] = data[pos + 5 : pos + 5 + slen]
        pos += 5 + slen

    msgs = sections.get(0x69, b"")
    p = 0
    entries: dict[tuple[str, str], list[str]] = {}
    while p < len(msgs):
        translations: list[str] = []
        source: str | None = None
        context: str | None = None
        while p < len(msgs):
            t = msgs[p]
            p += 1
            if t == 1:
                break
            elif t == 2:
                length = struct.unpack(">I", msgs[p : p + 4])[0]
                p += 4
                source = msgs[p : p + length].decode("utf-16-be")
                p += length
            elif t == 3:
                length = struct.unpack(">I", msgs[p : p + 4])[0]
                p += 4
                translations.append(msgs[p : p + length].decode("utf-16-be"))
                p += length
            elif t == 4:
                length = struct.unpack(">I", msgs[p : p + 4])[0]
                p += 4
                context = msgs[p : p + length].decode("utf-16-be")
                p += length
            elif t == 5:
                p += 4
            elif t == 6:
                length = struct.unpack(">I", msgs[p : p + 4])[0]
                p += 4
                source = msgs[p : p + length].decode("utf-8", errors="replace")
                p += length
            elif t == 7:
                length = struct.unpack(">I", msgs[p : p + 4])[0]
                p += 4
                context = msgs[p : p + length].decode("utf-8", errors="replace")
                p += length
            elif t == 8:
                length = struct.unpack(">I", msgs[p : p + 4])[0]
                p += 4
                p += length
            else:
                raise ValueError(f"Unknown .qm tag {t} at offset {p - 1} in {path}")
        if context is not None and source is not None:
            entries[(context, source)] = translations
    return entries


def collect_qafl_files() -> list[Path]:
    paths: list[Path] = []
    for pattern in QAFL_SOURCE_GLOBS:
        for match in sorted(glob.glob(str(REPO_ROOT / pattern))):
            paths.append(Path(match))
    return paths


def run_audit(check_qm_dir: Path | None) -> int:
    errors: list[str] = []
    warnings: list[str] = []

    qafl_files = collect_qafl_files()
    qafl_calls = extract_translation_calls(qafl_files)

    extra_files = [REPO_ROOT / p for p in EXTRA_PLURAL_FILES if (REPO_ROOT / p).exists()]
    extra_calls = extract_translation_calls(extra_files)

    ar = load_ts(AR_CATALOG)
    en = load_ts(EN_CATALOG)

    if ar["has_bom"]:
        errors.append("keepassxc_ar.ts contains a UTF-8 BOM (must be UTF-8 without BOM).")
    if en["has_bom"]:
        errors.append("keepassxc_en.ts contains a UTF-8 BOM (must be UTF-8 without BOM).")

    if ar["dup_contexts"]:
        for ctx, cnt in sorted(ar["dup_contexts"].items()):
            errors.append(f"keepassxc_ar.ts has duplicate <context> '{ctx}' ({cnt} blocks).")

    if ar["dup_messages"]:
        for ctx, src, cmt in ar["dup_messages"]:
            errors.append(f"keepassxc_ar.ts has duplicate message ({ctx!r}, {src!r}, comment={cmt!r}).")

    seen_qafl: set[tuple[str, str]] = set()
    missing_ar: list[str] = []
    unfinished_ar: list[str] = []
    plural_ar_errors: list[str] = []

    for call in qafl_calls:
        key = (call["context"], call["source"])
        seen_qafl.add(key)
        entry = ar["messages"].get(key)
        if entry is None:
            others = ar["by_source"].get(call["source"], [])
            hint = f" (exists under {others})" if others else ""
            missing_ar.append(
                f"  {call['file']}:{call['line']} [{call['context']}] {call['source']!r}{hint}"
            )
            continue
        if entry["type"] == "unfinished" or entry["empty"]:
            unfinished_ar.append(
                f"  {call['file']}:{call['line']} [{call['context']}] {call['source']!r}"
            )
            continue
        if call["has_n"]:
            if not entry["numerus"]:
                plural_ar_errors.append(
                    f"  {call['file']}:{call['line']} [{call['context']}] {call['source']!r}: code passes n but ar.ts lacks numerus='yes'"
                )
            elif len(entry["forms"]) != 6:
                plural_ar_errors.append(
                    f"  {call['file']}:{call['line']} [{call['context']}] {call['source']!r}: Arabic plural requires 6 numerusform entries, found {len(entry['forms'])}"
                )
        elif entry["numerus"] and call["kind"] != "QT_TRANSLATE_NOOP":
            plural_ar_errors.append(
                f"  {call['file']}:{call['line']} [{call['context']}] {call['source']!r}: ar.ts has numerus='yes' but code does not pass n"
            )

    # Check %n plurals in keepassxc_en.ts
    missing_en_plurals: list[str] = []
    checked_en_plurals: set[tuple[str, str]] = set()
    for call in qafl_calls + extra_calls:
        if not call["has_n"] or "%n" not in call["source"]:
            continue
        key = (call["context"], call["source"])
        if key in checked_en_plurals:
            continue
        checked_en_plurals.add(key)
        en_entry = en["messages"].get(key)
        if en_entry is None or not en_entry["numerus"] or en_entry["empty"] or len(en_entry["forms"]) < 2:
            missing_en_plurals.append(
                f"  {call['file']}:{call['line']} [{call['context']}] {call['source']!r}"
            )

    if missing_ar:
        errors.append(f"Missing Qafl strings in keepassxc_ar.ts ({len(missing_ar)}):\n" + "\n".join(missing_ar))
    if unfinished_ar:
        errors.append(f"Unfinished/empty Qafl strings in keepassxc_ar.ts ({len(unfinished_ar)}):\n" + "\n".join(unfinished_ar))
    if plural_ar_errors:
        errors.append(f"Arabic plural mismatches in keepassxc_ar.ts ({len(plural_ar_errors)}):\n" + "\n".join(plural_ar_errors))
    if missing_en_plurals:
        errors.append(f"Missing/incomplete %n English plurals in keepassxc_en.ts ({len(missing_en_plurals)}):\n" + "\n".join(missing_en_plurals))

    # Optional .qm check against a build directory
    if check_qm_dir is not None:
        share_qm = check_qm_dir / "share" / "translations" / "keepassxc_ar.qm"
        src_qm = check_qm_dir / "src" / "share" / "translations" / "keepassxc_ar.qm"
        if not share_qm.exists():
            errors.append(f"Compiled .qm not found: {share_qm}")
        else:
            qm_entries = load_qm(share_qm)
            ar_translated = {
                k for k, v in ar["messages"].items() if v["type"] != "unfinished" and not v["empty"]
            }
            missing_from_qm = sorted(ar_translated - set(qm_entries.keys()))
            if missing_from_qm:
                sample = "\n".join(f"  [{c}] {s!r}" for c, s in missing_from_qm[:15])
                errors.append(
                    f"{share_qm} is missing {len(missing_from_qm)} translated entries from keepassxc_ar.ts:\n{sample}"
                )
            if src_qm.exists():
                if src_qm.read_bytes() != share_qm.read_bytes():
                    errors.append(
                        f"Stale .qm shadowing detected! {src_qm} ({src_qm.stat().st_size} B) "
                        f"differs from {share_qm} ({share_qm.stat().st_size} B)."
                    )

    print(
        f"i18n_audit: scanned {len(qafl_files)} Qafl files, {len(seen_qafl)} unique (context, source) keys; "
        f"ar.ts contexts={len(ar['ctx_counts'])}, live_messages={len(ar['messages'])}"
    )
    for w in warnings:
        print(f"WARNING: {w}")
    if errors:
        print(f"\nFAILED with {len(errors)} issue category(ies):")
        for e in errors:
            print(f"\n[ERROR] {e}")
        return 1

    print("PASS: keepassxc_ar.ts and keepassxc_en.ts passed all i18n checks.")
    return 0


def _xml_escape(text: str) -> str:
    return escape(text, {'"': "&quot;", "'": "&apos;"})


def _format_unfinished_message(src: str, numerus: bool, indent: str = "    ") -> str:
    esc_src = _xml_escape(src)
    if numerus:
        return (
            f'{indent}<message numerus="yes">\n'
            f"{indent}    <source>{esc_src}</source>\n"
            f'{indent}    <translation type="unfinished">\n'
            f"{indent}        <numerusform></numerusform>\n"
            f"{indent}    </translation>\n"
            f"{indent}</message>\n"
        )
    return (
        f"{indent}<message>\n"
        f"{indent}    <source>{esc_src}</source>\n"
        f'{indent}    <translation type="unfinished"></translation>\n'
        f"{indent}</message>\n"
    )


def run_sync_ts(dry_run: bool) -> int:
    """Merge missing Qafl contexts/messages as unfinished stubs into all other keepassxc_*.ts catalogs."""
    qafl_files = collect_qafl_files()
    qafl_calls = extract_translation_calls(qafl_files)

    # Collect unique Qafl keys grouped by context, preserving order.
    by_ctx: dict[str, dict[str, bool]] = {}
    for call in qafl_calls:
        ctx = call["context"]
        src = call["source"]
        by_ctx.setdefault(ctx, {})
        by_ctx[ctx][src] = by_ctx[ctx].get(src, False) or call["has_n"]

    # Also include any Qafl* contexts from keepassxc_ar.ts (e.g. QT_TRANSLATE_NOOP tables).
    ar = load_ts(AR_CATALOG)
    for (ctx, src), info in ar["messages"].items():
        if "Qafl" in ctx or ctx == "Translator":
            by_ctx.setdefault(ctx, {})
            by_ctx[ctx][src] = by_ctx[ctx].get(src, False) or info["numerus"]

    other_catalogs = sorted(
        p for p in TRANSLATIONS_DIR.glob("keepassxc_*.ts") if p.name not in (AR_CATALOG.name, EN_CATALOG.name)
    )

    updated_files = 0
    total_added = 0

    for catalog in other_catalogs:
        raw_bytes = catalog.read_bytes()
        newline = "\r\n" if b"\r\n" in raw_bytes else "\n"
        text = raw_bytes.decode("utf-8-sig")
        parsed = load_ts(catalog)

        # Split into insertions into existing contexts and new contexts appended before </TS>.
        insertions_by_ctx: dict[str, list[str]] = {}
        new_contexts: list[tuple[str, list[str]]] = []

        for ctx, src_map in by_ctx.items():
            missing_entries: list[str] = []
            for src, is_numerus in src_map.items():
                if (ctx, src) not in parsed["messages"]:
                    missing_entries.append(_format_unfinished_message(src, is_numerus))
            if not missing_entries:
                continue
            if ctx in parsed["ctx_counts"]:
                insertions_by_ctx[ctx] = missing_entries
            else:
                new_contexts.append((ctx, missing_entries))

        if not insertions_by_ctx and not new_contexts:
            continue

        revised = text
        added_here = 0

        # Insert into existing contexts right before their closing </context>.
        for ctx, blocks in insertions_by_ctx.items():
            pat = re.compile(
                rf"(<context>\s*<name>{re.escape(_xml_escape(ctx))}</name>.*?)(</context>)",
                re.S,
            )
            payload = "".join(blocks).replace("\n", newline)

            def _inject(m: re.Match[str], pl: str = payload) -> str:
                return m.group(1) + pl + m.group(2)

            revised, count = pat.subn(_inject, revised, count=1)
            if count == 1:
                added_here += len(blocks)

        # Append brand-new contexts right before </TS>.
        if new_contexts:
            chunks: list[str] = []
            for ctx, blocks in new_contexts:
                chunk = f"<context>\n    <name>{_xml_escape(ctx)}</name>\n" + "".join(blocks) + "</context>\n"
                chunks.append(chunk)
                added_here += len(blocks)
            payload = "".join(chunks).replace("\n", newline)
            idx = revised.rfind("</TS>")
            if idx < 0:
                print(f"ERROR: Could not find </TS> in {catalog.name}", file=sys.stderr)
                return 1
            revised = revised[:idx] + payload + revised[idx:]

        # Validate well-formed XML before writing.
        ET.fromstring(revised.encode("utf-8"))
        updated_files += 1
        total_added += added_here
        if not dry_run:
            catalog.write_bytes(revised.encode("utf-8"))

    mode = "DRY-RUN" if dry_run else "SYNCED"
    print(f"{mode}: added {total_added} unfinished stub messages across {updated_files}/{len(other_catalogs)} catalogs.")
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--check-qm",
        type=Path,
        default=None,
        help="Verify compiled keepassxc_ar.qm in <build_dir> matches keepassxc_ar.ts and has no stale src/share shadow.",
    )
    parser.add_argument(
        "--sync-ts",
        action="store_true",
        help="Merge missing Qafl contexts/messages as unfinished stubs into all non-Arabic/non-English .ts catalogs.",
    )
    parser.add_argument(
        "--dry-run",
        action="store_true",
        help="Preview --sync-ts changes without modifying files.",
    )
    args = parser.parse_args()

    if args.sync_ts:
        return run_sync_ts(dry_run=args.dry_run)
    return run_audit(check_qm_dir=args.check_qm)


if __name__ == "__main__":
    raise SystemExit(main())
