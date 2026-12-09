#!/usr/bin/env python3
"""Qafl metrics guardrail: fail on new unscaled size literals in layout calls.

Scans src/gui/qafl/** and src/gui/styles/qafl/** for size-setting calls
(setFixed*, setMinimum*, setMaximum*, setContentsMargins, setSpacing) and
fails when a bare numeric literal other than 0/1 appears outside a
Metrics::s()/sf()/margins()/size() wrapper. Pixel sizes must come from
Qafl::Metrics so the UI zoom setting scales them (DESIGN.md sections 4, 20).

Justified exceptions live in scripts/qafl_metrics_allowlist.txt, one
"relative/path.cpp:LINE  # reason" entry per line. Exit 1 on any violation.
"""

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SCAN_DIRS = ["src/gui/qafl", "src/gui/styles/qafl"]
ALLOWLIST = ROOT / "scripts" / "qafl_metrics_allowlist.txt"
TARGETS = [
    "setFixedHeight", "setFixedWidth", "setFixedSize",
    "setMinimumHeight", "setMinimumWidth", "setMinimumSize",
    "setMaximumHeight", "setMaximumWidth", "setMaximumSize",
    "setContentsMargins", "setSpacing",
]
WRAPPERS = ["s", "sf", "margins", "marginsF", "size"]
ALLOWED_VALUES = {0.0, 1.0, -1.0}
BACKSLASH = chr(92)
NEWLINE = chr(10)


def blank_comments_and_strings(text):
    out = list(text)
    i = 0
    n = len(text)
    while i < n:
        c = text[i]
        nxt = text[i + 1] if i + 1 < n else ""
        if c == "/" and nxt == "/":
            while i < n and text[i] != NEWLINE:
                out[i] = " "
                i += 1
        elif c == "/" and nxt == "*":
            out[i] = out[i + 1] = " "
            i += 2
            while i < n and not (text[i] == "*" and i + 1 < n and text[i + 1] == "/"):
                if text[i] != NEWLINE:
                    out[i] = " "
                i += 1
            if i < n:
                out[i] = " "
                if i + 1 < n:
                    out[i + 1] = " "
                i += 2
        elif c == '"' or c == "'":
            quote = c
            out[i] = " "
            i += 1
            while i < n:
                if text[i] != NEWLINE:
                    out[i] = " "
                if text[i] == BACKSLASH and i + 1 < n:
                    if text[i + 1] != NEWLINE:
                        out[i + 1] = " "
                    i += 2
                    continue
                if text[i] == quote:
                    i += 1
                    break
                i += 1
        else:
            i += 1
    return "".join(out)


def find_calls(text, name):
    results = []
    for m in re.finditer(r"(?<![\w:])" + re.escape(name) + r"\s*\(", text):
        open_i = m.end() - 1
        depth = 0
        j = open_i
        while j < len(text):
            if text[j] == "(":
                depth += 1
            elif text[j] == ")":
                depth -= 1
                if depth == 0:
                    break
            j += 1
        if j < len(text):
            results.append((m.start(), open_i + 1, j))
    return results


def blank_wrapped(text):
    chars = list(text)
    pattern = re.compile(r"(?:Qafl::)?Metrics::(?:" + "|".join(WRAPPERS) + r")\s*\(")
    for m in pattern.finditer(text):
        open_i = m.end() - 1
        depth = 0
        j = open_i
        while j < len(text):
            if text[j] == "(":
                depth += 1
            elif text[j] == ")":
                depth -= 1
                if depth == 0:
                    break
            j += 1
        for k in range(m.start(), min(j + 1, len(chars))):
            if chars[k] != NEWLINE:
                chars[k] = " "
    return "".join(chars)


def load_allowlist():
    allowed = set()
    reasons = {}
    if ALLOWLIST.exists():
        for line in ALLOWLIST.read_text(encoding="utf-8").splitlines():
            line = line.strip()
            if not line or line.startswith("#"):
                continue
            entry, _, reason = line.partition("#")
            entry = entry.strip()
            allowed.add(entry)
            reasons[entry] = reason.strip()
    return allowed, reasons


def main():
    allowed, reasons = load_allowlist()
    violations = []
    allowed_hits = []
    literal_re = re.compile(r"(?<![\w.])-?\d+(?:\.\d+)?")
    hex_re = re.compile(r"0[xX][0-9a-fA-F]+")
    for scan_dir in SCAN_DIRS:
        for path in sorted((ROOT / scan_dir).rglob("*")):
            if path.suffix not in (".cpp", ".h"):
                continue
            rel = path.relative_to(ROOT).as_posix()
            text = blank_comments_and_strings(path.read_bytes().decode("utf-8"))
            text = hex_re.sub(lambda m: " " * len(m.group(0)), text)
            for name in TARGETS:
                for start, args_start, args_end in find_calls(text, name):
                    args = blank_wrapped(text[args_start:args_end])
                    for m in literal_re.finditer(args):
                        value = float(m.group(0))
                        if value in ALLOWED_VALUES:
                            continue
                        pos = args_start + m.start()
                        line_no = text.count(NEWLINE, 0, pos) + 1
                        key = f"{rel}:{line_no}"
                        entry = (key, name, m.group(0))
                        if key in allowed:
                            allowed_hits.append((key, name, m.group(0), reasons.get(key, "")))
                        else:
                            violations.append((key, name, m.group(0)))
    for key, name, lit, reason in allowed_hits:
        print(f"ALLOWED {key} {name}({lit})  {reason}")
    if violations:
        for key, name, lit in violations:
            print(f"::error file={key.split(':')[0]}::Unscaled size literal {lit} in {name}() at {key}; "
                  "wrap it in Metrics::s()/sf() or use a QaflMetrics token.")
            print(f"UNSCALED {key} {name} literal {lit}")
        print(f"check_qafl_metrics FAILED: {len(violations)} unscaled literal(s)")
        return 1
    print("check_qafl_metrics passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
