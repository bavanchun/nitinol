#!/usr/bin/env python3
"""Extract the static design tokens of end-4 from Appearance.qml.

Writes a C++ header with every value that is a literal (or refers to a literal
in the same block), and prints the remaining, run-time dependent properties as
a Markdown table so the port can compute them (colours, fonts, bar size).

Usage:
  tools/tokens-extract.py --header > src/ii/kit/tokens.h
  tools/tokens-extract.py --dynamic   # Markdown table for docs/PORTING.md
"""
import re
import sys
from fractions import Fraction
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "reference/end4/modules/common/Appearance.qml"
NUM = re.compile(r"^-?\d+(\.\d+)?$")
PROP = re.compile(r"^\s*(?:readonly\s+)?property\s+([\w.<>]+)\s+(\w+)\s*:\s*(.*?)\s*$")


def strip_comment(line):
    quote = None
    for i, c in enumerate(line):
        if quote:
            if c == quote:
                quote = None
        elif c in "\"'":
            quote = c
        elif line.startswith("//", i):
            return line[:i]
    return line


def block(text, name, parent=None):
    """Body of `name: QtObject {` or `property QtObject name: QtObject {`."""
    scope = block(text, parent) if parent else text
    m = re.search(r"(?:property\s+QtObject\s+)?\b%s\s*:\s*QtObject\s*\{" % re.escape(name), scope)
    if not m:
        raise SystemExit(f"block not found: {name}")
    depth, i = 1, m.end()
    while depth:
        depth += {"{": 1, "}": -1}.get(scope[i], 0)
        i += 1
    return scope[m.end():i - 1]


def top_level_lines(body):
    """Lines at nesting depth 0 of a block body, comments removed."""
    depth, out = 0, []
    for raw in body.splitlines():
        line = strip_comment(raw)
        if depth == 0 and line.strip():
            out.append(line)
        depth += line.count("{") - line.count("}")
        depth += line.count("[") - line.count("]") if depth else 0
    return out


def number(expr, known):
    """Evaluate a literal, a/b, or a name already known in this block."""
    expr = expr.strip()
    if NUM.match(expr):
        return float(expr) if "." in expr else int(expr)
    if expr in known:
        return known[expr]
    m = re.match(r"^(\d+)\s*/\s*(\d+)$", expr)
    if m:
        return float(Fraction(int(m.group(1)), int(m.group(2))))
    return None


def scalars(body, prefix, dynamic):
    known = {}
    for line in top_level_lines(body):
        m = PROP.match(line)
        if not m or m.group(1) == "QtObject":
            continue
        _, name, expr = m.groups()
        value = number(expr, known)
        if value is None:
            dynamic.append((f"{prefix}.{name}", expr))
        else:
            known[name] = value
    return known


def curves(body):
    out = {}
    for m in re.finditer(r"property\s+list<real>\s+(\w+)\s*:\s*\[([^\]]*)\]", body):
        out[m.group(1)] = [number(x, {}) for x in m.group(2).split(",")]
    return out


def axes(body):
    out = {}
    for m in re.finditer(r"property\s+var\s+(\w+)\s*:\s*\(\{(.*?)\}\)", body, re.S):
        pairs = re.findall(r'"(\w+)"\s*:\s*(-?\d+(?:\.\d+)?)', "\n".join(
            strip_comment(l) for l in m.group(2).splitlines()))
        out[m.group(1)] = [(k, float(v)) for k, v in pairs]
    return out


def animations(body, curve_names, durations, dynamic):
    out = {}
    for m in re.finditer(r"property\s+QtObject\s+(\w+)\s*:\s*QtObject\s*\{", body):
        name = m.group(1)
        inner = block(body, name)
        entry = {}
        for line in top_level_lines(inner):
            p = PROP.match(line)
            if not p:
                continue
            _, key, expr = p.groups()
            ref = expr.split(".")[-1]
            if key == "duration":
                entry[key] = number(expr, {}) if number(expr, {}) is not None else durations.get(ref)
            elif key == "velocity":
                entry[key] = number(expr, {})
            elif key == "bezierCurve" and ref in curve_names:
                entry["curve"] = ref
            elif key == "type" and expr != "Easing.BezierSpline":
                entry["easing"] = expr
            if key in ("duration", "velocity") and entry.get(key) is None:
                dynamic.append((f"animation.{name}.{key}", expr))
        out[name] = entry
    return out


def cpp(value):
    return repr(float(value)) + "f" if isinstance(value, float) else str(value)


def main():
    mode = sys.argv[1] if len(sys.argv) > 1 else "--header"
    text = SRC.read_text(encoding="utf-8")
    dynamic = []

    rounding = scalars(block(text, "rounding"), "rounding", dynamic)
    font = block(text, "font")
    pixel = scalars(block(font, "pixelSize"), "font.pixelSize", dynamic)
    scalars(block(font, "family"), "font.family", dynamic)
    font_axes = axes(block(font, "variableAxes"))
    curve_body = block(text, "animationCurves")
    curve_map = curves(curve_body)
    durations = scalars(curve_body, "animationCurves", [])
    anims = animations(block(text, "animation"), curve_map, durations, dynamic)
    sizes = scalars(block(text, "sizes"), "sizes", dynamic)
    for m in re.finditer(r"^\s*property\s+color\s+(\w+)\s*:\s*(.+?)\s*$", text, re.M):
        dynamic.append((f"colors.{m.group(1)}", strip_comment(m.group(2)).strip()))

    if mode == "--dynamic":
        print("| Property | QML expression |\n|---|---|")
        for name, expr in dynamic:
            print(f"| `{name}` | `{expr.replace('|', chr(92) + '|')}` |")
        return 0

    o = []
    o.append("// Generated by tools/tokens-extract.py from")
    o.append("// reference/end4/modules/common/Appearance.qml. Do not edit by hand.")
    o.append("// Only literal values live here; colours, font families and sizes that")
    o.append("// depend on configuration are computed at run time.")
    o.append("#pragma once\n")
    o.append("#include <array>\n#include <string_view>\n")
    o.append("namespace ii::tokens {\n")
    for title, table, ctype in (("rounding", rounding, "int"), ("font_px", pixel, "int"), ("sizes", sizes, "float")):
        o.append(f"namespace {title} {{")
        for k, v in table.items():
            o.append(f"inline constexpr {ctype} {k} = {cpp(float(v)) if ctype == 'float' else int(v)};")
        o.append("}\n")
    o.append("struct FontAxis {\n  std::string_view tag;\n  float value;\n};\nnamespace font_axes {")
    for k, pairs in font_axes.items():
        body = ", ".join(f'{{"{t}", {cpp(v)}}}' for t, v in pairs)
        o.append(f"inline constexpr std::array<FontAxis, {len(pairs)}> {k} = {{{{{body}}}}};")
    o.append("}\n")
    o.append("// Bezier splines in Qt's Easing.BezierSpline layout: groups of\n// (c1x, c1y, c2x, c2y, endx, endy), starting from (0, 0).\nnamespace curves {")
    for k, vals in curve_map.items():
        o.append(f"inline constexpr std::array<float, {len(vals)}> {k} = {{{', '.join(cpp(float(v)) for v in vals)}}};")
    o.append("}\n")
    o.append("namespace anim {")
    for k, e in anims.items():
        o.append(f"namespace {k} {{")
        if e.get("duration") is not None:
            o.append(f"inline constexpr int duration_ms = {int(e['duration'])};")
        if e.get("velocity") is not None:
            o.append(f"inline constexpr int velocity = {int(e['velocity'])};")
        if "curve" in e:
            o.append(f"inline constexpr auto& curve = curves::{e['curve']};")
        if "easing" in e:
            o.append(f"// easing: {e['easing']}")
        o.append("}")
    o.append("}\n")
    o.append("} // namespace ii::tokens")
    print("\n".join(o))
    return 0


if __name__ == "__main__":
    sys.exit(main())
