#!/usr/bin/env python3
"""Generate the default config.json of end-4 from the JsonAdapter declaration
in reference/end4/modules/common/Config.qml.

The output is the only config fixture tests may use: a real user config must
never be committed. Values that are QML expressions rather than literals are
reported on stderr and written as null.

Usage: tools/config-defaults-extract.py [Config.qml] > defaults/config.json
"""
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DEFAULT_SRC = ROOT / "reference/end4/modules/common/Config.qml"

def strip_comments(text):
    """Remove // and /* */ comments that are outside string literals."""
    out, i, n, quote = [], 0, len(text), None
    while i < n:
        c = text[i]
        if quote:
            out.append(c)
            if c == "\\" and i + 1 < n:
                out.append(text[i + 1])
                i += 1
            elif c == quote:
                quote = None
        elif c in "\"'`":
            quote = c
            out.append(c)
        elif text.startswith("//", i):
            while i < n and text[i] != "\n":
                i += 1
            continue
        elif text.startswith("/*", i):
            i = text.index("*/", i) + 2
            continue
        else:
            out.append(c)
        i += 1
    return "".join(out)


def balanced_end(text, start):
    """Index just past the bracket that closes the one at text[start]."""
    pairs = {"{": "}", "[": "]", "(": ")"}
    stack, i, quote = [], start, None
    while i < len(text):
        c = text[i]
        if quote:
            if c == "\\":
                i += 1
            elif c == quote:
                quote = None
        elif c in "\"'`":
            quote = c
        elif c in pairs:
            stack.append(pairs[c])
        elif stack and c == stack[-1]:
            stack.pop()
            if not stack:
                return i + 1
        i += 1
    raise ValueError("unbalanced brackets")


def js_literal(text):
    """Parse a JS literal (JSON plus single quotes, bare keys, trailing commas)."""
    t = text.strip().rstrip(";").strip()
    if len(t) >= 2 and t[0] == t[-1] == "`" and "${" not in t:
        return t[1:-1]
    try:
        return json.loads(t)
    except ValueError:
        pass
    t = re.sub(r"'((?:[^'\\]|\\.)*)'", lambda m: json.dumps(m.group(1)), t)
    t = re.sub(r"([{,]\s*)([A-Za-z_]\w*)\s*:", r'\1"\2":', t)
    t = re.sub(r",(\s*[}\]])", r"\1", t)
    return json.loads(t)


def parse_object(body, path, problems):
    """Parse the inside of a JsonAdapter/JsonObject block into a dict."""
    result, i = {}, 0
    while True:
        m = re.compile(r"property\s+[\w.<>]+\s+(\w+)\s*:\s*").search(body, i)
        if not m:
            return result
        name, j = m.group(1), m.end()
        if body.startswith("JsonObject", j):
            open_at = body.index("{", j)
            end = balanced_end(body, open_at)
            result[name] = parse_object(body[open_at + 1:end - 1], path + [name], problems)
        elif body[j] in "[{":
            end = balanced_end(body, j)
            try:
                result[name] = js_literal(body[j:end])
            except ValueError:
                problems.append(".".join(path + [name]))
                result[name] = None
        else:
            end = body.find("\n", j)
            end = len(body) if end < 0 else end
            try:
                result[name] = js_literal(body[j:end])
            except ValueError:
                problems.append(".".join(path + [name]))
                result[name] = None
        i = end


def main():
    src = Path(sys.argv[1]) if len(sys.argv) > 1 else DEFAULT_SRC
    text = strip_comments(src.read_text(encoding="utf-8"))
    open_at = re.search(r"\bJsonAdapter\s*\{", text).end() - 1
    body = text[open_at + 1:balanced_end(text, open_at) - 1]
    problems = []
    data = parse_object(body, [], problems)
    json.dump(data, sys.stdout, indent=2, ensure_ascii=False)
    sys.stdout.write("\n")
    for p in problems:
        print(f"non-literal default, written as null: {p}", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
