#!/usr/bin/env python3
"""Structural comparison of two crops of the end-4 Resources widget.

Used by tools/golden-diff.sh. Text glyph shapes are not compared (the two text
rasterisers differ by design); the pie discs, their knockout holes, colours and
geometry are. Every metric yields a score where <= 1 passes. Calibration wants
repeat captures and synthetic near-misses to stay <= margin_floor and synthetic
real differences to reach >= margin_ceiling.
"""
import argparse
import glob
import json
import math
import os
import re
import subprocess
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
DEFAULT_THRESHOLDS = os.path.join(HERE, "fixture", "golden-thresholds.json")
INF = float("inf")
WIN = 22  # window edge in px


# --------------------------------------------------------------------------- io
def load_png(path):
    """Return an (H, W, 3) float array. Uses ImageMagick; there is no PIL here."""
    dims = subprocess.run(["magick", path, "-format", "%w %h", "info:"], check=True,
                          capture_output=True, text=True).stdout.split()
    w, h = int(dims[0]), int(dims[1])
    raw = subprocess.run(["magick", path, "-depth", "8", "rgba:-"], check=True,
                         capture_output=True).stdout
    if len(raw) != w * h * 4:
        raise ValueError(f"{path}: unexpected pixel data size")
    return np.frombuffer(raw, dtype=np.uint8).reshape(h, w, 4)[:, :, :3].astype(np.float64)


def load_thresholds(path):
    with open(path, encoding="utf-8") as f:
        return json.load(f)


# ----------------------------------------------------------------------- helpers
def modal_color(img):
    flat = np.rint(img.reshape(-1, 3)).astype(np.int64)
    packed = (flat[:, 0] << 16) | (flat[:, 1] << 8) | flat[:, 2]
    vals, counts = np.unique(packed, return_counts=True)
    v = int(vals[np.argmax(counts)])
    return np.array([(v >> 16) & 255, (v >> 8) & 255, v & 255], dtype=np.float64)


def color_dist(img, color):
    return np.abs(img - color).max(axis=-1)


def runs(mask1d):
    out, start = [], None
    for i, v in enumerate(mask1d):
        if v and start is None:
            start = i
        elif not v and start is not None:
            out.append((start, i))
            start = None
    if start is not None:
        out.append((start, len(mask1d)))
    return out


def bilinear(img, ys, xs):
    h, w = img.shape[:2]
    ys = np.clip(ys, 0, h - 1)
    xs = np.clip(xs, 0, w - 1)
    y0 = np.floor(ys).astype(int)
    x0 = np.floor(xs).astype(int)
    y1 = np.minimum(y0 + 1, h - 1)
    x1 = np.minimum(x0 + 1, w - 1)
    fy = (ys - y0)[..., None]
    fx = (xs - x0)[..., None]
    return (img[y0, x0] * (1 - fy) * (1 - fx) + img[y0, x1] * (1 - fy) * fx +
            img[y1, x0] * fy * (1 - fx) + img[y1, x1] * fy * fx)


# ---------------------------------------------------------------------- analysis
def analyse(img, th):
    """Detect discs and text. Returns a dict, or raises ValueError."""
    bg = modal_color(img)
    dist = color_dist(img, bg)
    fg = dist > th["fg_distance"]
    cols = fg.any(axis=0)
    discs = []
    for x0, x1 in runs(cols):
        if not th["disc_size_min"] <= x1 - x0 <= th["disc_size_max"]:
            continue
        rows = fg[:, x0:x1].any(axis=1)
        for y0, y1 in runs(rows):
            if th["disc_size_min"] <= y1 - y0 <= th["disc_size_max"]:
                discs.append(subpixel_disc(img, dist, x0, x1, y0, y1))
    discs.sort(key=lambda d: d["cx"])
    return {"bg": bg, "dist": dist, "fg": fg, "discs": discs, "img": img}


def edge_cross(cov, cy, cx, dy, dx):
    """Distance from (cy, cx) along (dy, dx) where coverage falls through 0.5, or None."""
    r = np.arange(7.0, 11.3, 0.05)
    prof = bilinear(cov, cy + dy * r, cx + dx * r)[:, 0]
    inside = np.where(prof >= 0.5)[0]
    if len(inside) == 0 or inside[-1] + 1 >= len(r):
        return None
    i = inside[-1]
    f = (prof[i] - 0.5) / (prof[i] - prof[i + 1])
    return r[i] + f * (r[i + 1] - r[i])


def subpixel_disc(img, dist, x0, x1, y0, y1):
    """Edge-based centre and size: crossings of 50% coverage on the two axes."""
    ex0, ex1 = max(x0 - 1, 0), min(x1 + 1, img.shape[1])
    ey0, ey1 = max(y0 - 1, 0), min(y1 + 1, img.shape[0])
    d = dist[ey0:ey1, ex0:ex1]
    cov = np.clip(d / (0.5 * d.max()), 0, 1)[..., None]  # track is half the fill's distance
    cx, cy = (x0 + x1 - 1) / 2 - ex0, (y0 + y1 - 1) / 2 - ey0
    w = h = float(min(x1 - x0, y1 - y0))
    for _ in range(3):
        e = [edge_cross(cov, cy, cx, dy, dx) for dy, dx in ((0, -1), (0, 1), (-1, 0), (1, 0))]
        if any(v is None for v in e):
            break
        cx += (e[1] - e[0]) / 2
        cy += (e[3] - e[2]) / 2
        w, h = e[0] + e[1], e[2] + e[3]
    return {"w": w, "h": h, "cx": cx + ex0, "cy": cy + ey0, "x1": x1}


def disc_window(a, disc):
    off = np.arange(WIN) - (WIN - 1) / 2
    ys = disc["cy"] + off[:, None] + 0 * off[None, :]
    xs = disc["cx"] + off[None, :] + 0 * off[:, None]
    return bilinear(a["img"], ys, xs)


def classify(win, bg, th):
    d = color_dist(win, bg)
    top = d >= 0.9 * d.max()
    if not top.any():
        return None
    fill = modal_color(win[top][None, :, :])
    anchors = np.stack([bg, (bg + fill) / 2, fill])
    cls = np.argmin(((win[:, :, None, :] - anchors[None, None, :, :]) ** 2).sum(-1), axis=-1)
    return cls, anchors  # classes: 0 bg, 1 track, 2 fill


def erode(mask):
    """3x3 binary erosion without scipy."""
    p = np.pad(mask, 1, constant_values=False)
    out = mask.copy()
    for dy in (0, 1, 2):
        for dx in (0, 1, 2):
            out &= p[dy:dy + mask.shape[0], dx:dx + mask.shape[1]]
    return out


def class_median(win, mask, minpx):
    """Median colour of the class interior (edge pixels blend with neighbours)."""
    core = erode(mask)
    if core.sum() < minpx:
        return None
    return np.median(win[core], axis=0)


def ring_fill_fraction(win, anchors, radii=(7.6, 8.0, 8.4), n=720):
    """Share of fill among non-background samples on rings between the glyph and the pie edge."""
    c = (WIN - 1) / 2
    ang = np.linspace(0, 2 * np.pi, n, endpoint=False)
    nf = nt = 0
    for r in radii:
        s = bilinear(win, c - r * np.cos(ang), c + r * np.sin(ang))
        cls = np.argmin(((s[:, None, :] - anchors[None, :, :]) ** 2).sum(-1), axis=-1)
        nf += int((cls == 2).sum())
        nt += int((cls == 1).sum())
    return nf / max(nf + nt, 1)


def disc_features(a, k, th):
    disc = a["discs"][k]
    win = disc_window(a, disc)
    found = classify(win, a["bg"], th)
    if found is None:
        raise ValueError("disc has no foreground")
    cls, anchors = found
    off = np.arange(WIN) - (WIN - 1) / 2
    yy, xx = np.meshgrid(off, off, indexing="ij")
    rad = np.hypot(yy, xx)
    hole = (cls == 0) & (rad <= th["hole_radius"])
    mp = th["min_class_pixels"]
    return {
        "fill_frac": ring_fill_fraction(win, anchors),
        "fill_ring": (cls == 2) & (rad >= 6.5) & (rad <= 9.2),
        "hole_n": int(hole.sum()),
        "hole_c": (float(xx[hole].mean()), float(yy[hole].mean())) if hole.any() else None,
        "c_bg": class_median(win, cls == 0, mp),
        "c_fill": class_median(win, cls == 2, mp),
        "c_track": class_median(win, cls == 1, mp),
    }


def text_features(a, k, th):
    """Ink of item k: columns between disc k and disc k+1 (or the image edge)."""
    width = a["img"].shape[1]
    x0 = int(round(a["discs"][k]["cx"] + WIN / 2))
    x1 = int(round(a["discs"][k + 1]["cx"] - WIN / 2)) if k + 1 < len(a["discs"]) else width
    d = a["dist"][:, x0:x1]
    ink = d > th["fg_distance"]
    if ink.sum() < th["text_min_pixels"]:
        return {"n": int(ink.sum()), "cy": None, "color": None}
    prof = np.clip(d / d.max(), 0, 1).max(axis=1)
    cy = float((np.arange(len(prof)) * prof).sum() / prof.sum())
    sub = a["img"][:, x0:x1][d >= 0.9 * d.max()]
    return {"n": int(ink.sum()), "cy": cy, "color": np.median(sub, axis=0)}


# ------------------------------------------------------------------------ scoring
def ratio_score(value, lo, hi):
    if value <= 0:
        return INF
    return math.log(value) / math.log(hi) if value >= 1 else math.log(value) / math.log(lo)


def cdiff(a, b):
    if a is None or b is None:
        return None
    return float(np.abs(a - b).max())


def compare(ref, cand, th):
    """Return a list of (name, value, limit, score) for ref vs cand arrays."""
    a, b = analyse(ref, th), analyse(cand, th)
    out = []

    def add(name, value, limit, score):
        out.append({"name": name, "value": value, "limit": limit, "score": score})

    na, nb = len(a["discs"]), len(b["discs"])
    add("disc_count", f"{na} vs {nb}", "equal", 0.0 if na == nb and na > 0 else INF)
    if na != nb or na == 0:
        return out
    add("bg_color", cdiff(a["bg"], b["bg"]), th["color_bg"], cdiff(a["bg"], b["bg"]) / th["color_bg"])

    worst = {}

    def keep(name, value, limit, score):
        if name not in worst or score > worst[name]["score"]:
            worst[name] = {"name": name, "value": value, "limit": limit, "score": score}

    for k in range(na):
        da, db = a["discs"][k], b["discs"][k]
        keep("bbox_w", abs(da["w"] - db["w"]), th["bbox_px"], abs(da["w"] - db["w"]) / th["bbox_px"])
        keep("bbox_h", abs(da["h"] - db["h"]), th["bbox_px"], abs(da["h"] - db["h"]) / th["bbox_px"])
        keep("vcenter", abs(da["cy"] - db["cy"]), th["vcenter_px"], abs(da["cy"] - db["cy"]) / th["vcenter_px"])
        if k + 1 < na:
            pa = a["discs"][k + 1]["cx"] - da["cx"]
            pb = b["discs"][k + 1]["cx"] - db["cx"]
            keep("pitch", abs(pa - pb), th["pitch_px"], abs(pa - pb) / th["pitch_px"])
        fa, fb = disc_features(a, k, th), disc_features(b, k, th)
        df = abs(fa["fill_frac"] - fb["fill_frac"])
        keep("fill_fraction", df, th["fill_fraction"], df / th["fill_fraction"])
        union = int((fa["fill_ring"] | fb["fill_ring"]).sum())
        iou = int((fa["fill_ring"] & fb["fill_ring"]).sum()) / union if union else 1.0
        keep("fill_iou", iou, th["fill_iou"], (1 - iou) / (1 - th["fill_iou"]))
        if fa["hole_n"] < th["hole_min_pixels"] or fb["hole_n"] < th["hole_min_pixels"]:
            keep("hole_present", f"{fa['hole_n']} vs {fb['hole_n']} px", ">=%d" % th["hole_min_pixels"], INF)
        else:
            r = fb["hole_n"] / fa["hole_n"]
            keep("hole_ratio", r, f"{th['hole_ratio_min']}..{th['hole_ratio_max']}",
                 ratio_score(r, th["hole_ratio_min"], th["hole_ratio_max"]))
            dc = math.hypot(fa["hole_c"][0] - fb["hole_c"][0], fa["hole_c"][1] - fb["hole_c"][1])
            keep("hole_centroid", dc, th["hole_centroid_px"], dc / th["hole_centroid_px"])
        for key, lim in (("c_fill", "color_fill"), ("c_track", "color_track"), ("c_bg", "color_bg")):
            d = cdiff(fa[key], fb[key])
            if d is None:  # class too small to measure in one image; the fill checks cover it
                continue
            keep("disc_" + key, d, th[lim], d / th[lim])
        ta, tb = text_features(a, k, th), text_features(b, k, th)
        if ta["cy"] is None or tb["cy"] is None:
            ok = ta["cy"] is None and tb["cy"] is None
            keep("text_ink", f"{ta['n']} vs {tb['n']} px", ">=%d" % th["text_min_pixels"], 0.0 if ok else INF)
        else:
            keep("text_ink", f"{ta['n']} vs {tb['n']} px", ">=%d" % th["text_min_pixels"], 0.0)
            dv = abs(ta["cy"] - tb["cy"])
            keep("text_vcenter", dv, th["text_vcenter_px"], dv / th["text_vcenter_px"])
            dc = cdiff(ta["color"], tb["color"])
            keep("text_color", dc, th["text_color"], dc / th["text_color"])
    out.extend(worst.values())
    return out


def popup_compare(ref, cand, th):
    out = []
    (h1, w1), (h2, w2) = ref.shape[:2], cand.shape[:2]
    for name, x, y in (("popup_width", w1, w2), ("popup_height", h1, h2)):
        f = abs(x - y) / max(x, y)
        out.append({"name": name, "value": f"{x} vs {y}", "limit": th["popup_size_frac"],
                    "score": f / th["popup_size_frac"]})
    d = cdiff(modal_color(ref), modal_color(cand))
    out.append({"name": "popup_bg_color", "value": d, "limit": th["popup_bg_color"], "score": d / th["popup_bg_color"]})

    def bands(img):
        fg = color_dist(img, modal_color(img)) > th["fg_distance"]
        return len([r for r in runs(fg.any(axis=1)) if r[1] - r[0] >= 3])

    ba, bb = bands(ref), bands(cand)
    out.append({"name": "popup_row_bands", "value": f"{ba} vs {bb}", "limit": "equal", "score": 0.0 if ba == bb else INF})
    return out


def surface_compare(ref, cand):
    """Generic per-pixel metrics for whole-surface crops (bar, popup). No pass/fail: thresholds are proposed from
    repeat captures by --surface-calibrate. Returns rows with value only (score is None)."""
    if ref.shape != cand.shape:
        return [{"name": "size", "value": f"{ref.shape[1]}x{ref.shape[0]} vs {cand.shape[1]}x{cand.shape[0]}",
                 "limit": "equal", "score": None}]
    d = np.abs(ref - cand).max(axis=-1)
    return [
        {"name": "size", "value": f"{ref.shape[1]}x{ref.shape[0]}", "limit": "equal", "score": None},
        {"name": "mean_abs", "value": float(np.abs(ref - cand).mean()), "limit": None, "score": None},
        {"name": "px_gt8_frac", "value": float((d > 8).mean()), "limit": None, "score": None},
        {"name": "px_gt32_frac", "value": float((d > 32).mean()), "limit": None, "score": None},
        {"name": "p99_chan", "value": float(np.percentile(d, 99)), "limit": None, "score": None},
    ]


def print_surface(rows, title=""):
    if title:
        print(title)
    print(f"  {'metric':<14}{'value':>26}")
    for m in rows:
        v = m["value"]
        print(f"  {m['name']:<14}{(f'{v:.5f}' if isinstance(v, float) else str(v)):>26}")


def passed(metrics):
    return all(m["score"] <= 1.0 for m in metrics)


def fmt(v):
    return f"{v:.3f}" if isinstance(v, float) else str(v)


def print_table(metrics, title=""):
    if title:
        print(title)
    print(f"  {'metric':<16}{'value':>22}{'limit':>12}{'score':>8}  result")
    for m in metrics:
        s = m["score"]
        print(f"  {m['name']:<16}{fmt(m['value']):>22}{fmt(m['limit']):>12}{s:>8.2f}  {'ok' if s <= 1 else 'FAIL'}")


# --------------------------------------------------------------------- synthetic
def render_synthetic(shift=(0.0, 0.0), items=None, bg=(233, 227, 238), fill=(104, 84, 150), text_variant=0,
                     text_color=(74, 68, 88), text_dy=0.0, text_visible=True, ss=4):
    """Draw a three-item Resources-like widget at ss-times supersampling."""
    width, height = 161, 40
    base_items = [
        {"x": 14.0, "progress": 0.62, "tx": 26.0},
        {"x": 67.0, "progress": 0.25, "tx": 79.0},
        {"x": 120.0, "progress": 0.37, "tx": 132.0},
    ]
    items = items or [{} for _ in base_items]
    bg, fill, text_color = np.array(bg, float), np.array(fill, float), np.array(text_color, float)
    ys, xs = np.mgrid[0:height * ss, 0:width * ss]
    gy = (ys + 0.5) / ss - shift[1]
    gx = (xs + 0.5) / ss - shift[0]
    canvas = np.empty((height * ss, width * ss, 3))
    canvas[:] = bg
    for base, over in zip(base_items, items):
        p = {**base, "radius": 10.0, "dx": 0.0, "dy": 0.0, "hole": True, "hole_dx": 0.0,
             "start": 0.0, "fill": fill, "track_off": 0.0, "glyph": 1.0, **over}
        p["fill"] = np.array(p["fill"], float)
        cx, cy = p["x"] + p["dx"], 20.0 + p["dy"]
        rad = np.hypot(gx - cx, gy - cy)
        track = (bg + p["fill"]) / 2 + p["track_off"]
        canvas[rad <= p["radius"]] = track
        theta = (np.degrees(np.arctan2(gx - cx, -(gy - cy))) - p["start"]) % 360.0
        canvas[(rad <= p["radius"] - 0.5) & (theta < 360.0 * p["progress"])] = p["fill"]
        if p["hole"]:
            lx, ly = (gx - cx - p["hole_dx"]) / p["glyph"], (gy - cy) / p["glyph"]
            glyph = ((np.abs(lx) <= 5) & (np.abs(ly) <= 4)) | ((lx >= 1) & (lx <= 5) & (ly >= -6) & (ly <= -4))
            canvas[glyph & (rad <= p["radius"])] = bg
        if text_visible:
            ncell = 3 if p["progress"] >= 1 else 2
            left = p["tx"] + (25 - 8.5 * ncell) / 2
            for c in range(ncell):
                x0, x1 = left + 8.5 * c + 1.0, left + 8.5 * c + 7.5
                y0, y1 = 14.5 + text_dy, 25.5 + text_dy
                gx_in, gy_in = (gx >= x0) & (gx <= x1), (gy >= y0) & (gy <= y1)
                box = gx_in & gy_in
                if text_variant == 0:
                    ink = box & ~((gx > x0 + 1.5) & (gx < x1 - 1.5) & (gy > y0 + 1.5) & (gy < y1 - 1.5))
                else:
                    ink = box & ((gx < x0 + 1.5) | (np.abs(gy - (y0 + y1) / 2) < 0.8) | (gy < y0 + 1.5))
                canvas[ink] = text_color
    out = canvas.reshape(height, ss, width, ss, 3).mean(axis=(1, 3))
    return np.round(out)


def run_self_test(th):
    base = render_synthetic()
    cases_pass = {
        "identical": render_synthetic(),
        "shift 0.3 px + different text": render_synthetic(shift=(0.3, 0.3), text_variant=1),
        "shift -0.3 px x only": render_synthetic(shift=(-0.3, 0.0)),
    }
    err = (186, 26, 26)
    ceil_cases = {
        "progress +0.05": render_synthetic(items=[{"progress": 0.67}, {}, {}]),
        "pie start angle +30deg": render_synthetic(items=[{"start": 30.0}, {}, {}]),
        "hole filled": render_synthetic(items=[{}, {"hole": False}, {}]),
        "glyph scaled to 0.6": render_synthetic(items=[{}, {"glyph": 0.6}, {}]),
        "glyph moved 3 px": render_synthetic(items=[{}, {"hole_dx": 3.0}, {}]),
        "fill colour +16": render_synthetic(items=[{}, {}, {"fill": (120, 100, 166)}]),
        "track colour +16": render_synthetic(items=[{}, {"track_off": 16.0}, {}]),
        "background +16": render_synthetic(bg=(249, 243, 254)),
        "disc moved 3 px (vertical)": render_synthetic(items=[{}, {"dy": 3.0}, {}]),
        "disc moved 5 px (horizontal)": render_synthetic(items=[{}, {"dx": 5.0}, {}]),
        "disc scaled to 18 px": render_synthetic(items=[{"radius": 9.0}, {}, {}]),
        "text moved 4 px": render_synthetic(text_dy=4.0),
        "text colour +30": render_synthetic(text_color=(104, 98, 118)),
        "text missing": render_synthetic(text_visible=False),
    }
    failures = 0
    floor_worst = {}
    for name, img in cases_pass.items():
        m = compare(base, img, th)
        ok = passed(m)
        print(f"[{'ok' if ok else 'FAIL'}] must pass: {name}")
        if not ok:
            failures += 1
            print_table(m)
        for x in m:
            floor_worst[x["name"]] = max(floor_worst.get(x["name"], 0.0), x["score"])
    ceil_best = {}
    for name, img in ceil_cases.items():
        m = compare(base, img, th)
        ok = not passed(m)
        failing = ", ".join(f"{x['name']}={x['score']:.2f}" for x in m if x["score"] > 1)
        print(f"[{'ok' if ok else 'FAIL'}] must fail: {name}  ({failing or 'nothing failed'})")
        if not ok:
            failures += 1
        for x in m:
            ceil_best[x["name"]] = max(ceil_best.get(x["name"], 0.0), x["score"])
    print("\nmargins (score 1.0 == threshold):")
    print(f"  {'metric':<16}{'worst floor':>12}{'best ceiling':>14}")
    for name in sorted(set(floor_worst) | set(ceil_best)):
        f, c = floor_worst.get(name, 0.0), ceil_best.get(name, 0.0)
        bad_f = f > th["margin_floor"]
        bad_c = c < th["margin_ceiling"] and name not in ("disc_count", "bg_color_unused")
        flag = "  <-- floor too high" if bad_f else ("  <-- no failing case reaches 1.5x" if bad_c else "")
        print(f"  {name:<16}{f:>12.2f}{c:>14.2f}{flag}")
        failures += bad_f + bad_c
    print("\nself-test:", "FAILED" if failures else "all checks passed")
    return 1 if failures else 0


# ------------------------------------------------------------------- calibration
def run_calibrate(directory, th):
    files = {}
    for path in glob.glob(os.path.join(directory, "*.png")):
        m = re.fullmatch(r"([a-z0-9]+)-(\d+)\.png", os.path.basename(path))
        if m:
            files.setdefault(m.group(1), {})[int(m.group(2))] = path
    if not files:
        print(f"no <fixture>-<n>.png captures in {directory}", file=sys.stderr)
        return 2
    failures = 0
    for fx in sorted(files):
        runs_ = files[fx]
        if len(runs_) < 2:
            continue
        a, b = (runs_[k] for k in sorted(runs_)[:2])
        m = compare(load_png(a), load_png(b), th)
        worst = max(x["score"] for x in m)
        ok = worst <= th["margin_floor"]
        print(f"[{'ok' if ok else 'FAIL'}] repeat {fx}: worst score {worst:.2f} (floor limit {th['margin_floor']})")
        if not ok:
            print_table(m)
            failures += 1
    if "mid" in files and "wrong" in files:
        m = compare(load_png(files["mid"][min(files["mid"])]), load_png(files["wrong"][min(files["wrong"])]), th)
        ok = not passed(m)
        failing = ", ".join(f"{x['name']}={x['score']:.2f}" for x in m if x["score"] > 1)
        print(f"[{'ok' if ok else 'FAIL'}] mid vs wrong must fail  ({failing or 'nothing failed'})")
        failures += 0 if ok else 1
    else:
        print("mid/wrong captures missing, ceiling check skipped")
    print("calibrate:", "FAILED" if failures else "passed")
    return 1 if failures else 0


# ----------------------------------------------------------------------------- cli
def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--thresholds", default=DEFAULT_THRESHOLDS)
    ap.add_argument("--self-test", action="store_true")
    ap.add_argument("--calibrate", metavar="DIR")
    ap.add_argument("--check-discs", metavar="PNG", help="exit 0 only if PNG shows three pie discs (capture sanity)")
    ap.add_argument("--measure", metavar="PNG", help="print the pie fill fraction of each disc (live-data checks)")
    ap.add_argument("--popup", action="store_true", help="compare popup captures (informational)")
    ap.add_argument("--surface", action="store_true",
                    help="generic per-pixel metrics for whole-surface crops (bar, popup); no pass/fail")
    ap.add_argument("--crop-height", metavar="PX", type=int,
                    help="with --surface: compare only the top PX rows (the bar itself; the layer's lower strip is "
                         "transparent and shows whatever is under it)")
    ap.add_argument("--out", metavar="DIR", help="write montage.png here")
    ap.add_argument("ref", nargs="?")
    ap.add_argument("cand", nargs="?")
    args = ap.parse_args()
    th = load_thresholds(args.thresholds)
    if args.check_discs:
        try:
            return 0 if len(analyse(load_png(args.check_discs), th)["discs"]) == 3 else 1
        except (OSError, ValueError, subprocess.CalledProcessError):
            return 1
    if args.measure:
        try:
            a = analyse(load_png(args.measure), th)
            print(" ".join("%.3f" % disc_features(a, k, th)["fill_frac"] for k in range(len(a["discs"]))))
        except (OSError, ValueError, subprocess.CalledProcessError) as exc:
            print("measure failed: %s" % exc, file=sys.stderr)
            return 1
        return 0
    if args.self_test:
        return run_self_test(th)
    if args.calibrate:
        return run_calibrate(args.calibrate, th)
    if not (args.ref and args.cand):
        ap.error("need REF.png CAND.png, --self-test or --calibrate DIR")
    ref, cand = load_png(args.ref), load_png(args.cand)
    if args.crop_height is not None:
        if not args.surface:
            ap.error("--crop-height needs --surface")
        if args.crop_height <= 0 or args.crop_height > min(ref.shape[0], cand.shape[0]):
            ap.error(f"--crop-height must be 1..{min(ref.shape[0], cand.shape[0])}")
        ref, cand = ref[:args.crop_height], cand[:args.crop_height]
    if args.out:
        os.makedirs(args.out, exist_ok=True)
        crop = ["-crop", f"x{args.crop_height}+0+0", "+repage"] if args.crop_height is not None else []
        subprocess.run(["magick", args.ref, args.cand, *crop, "-background", "none",
                        "-append" if args.popup else "+append",
                        "-filter", "point", "-resize", "400%", os.path.join(args.out, "montage.png")], check=True)
    if args.surface:
        print_surface(surface_compare(ref, cand), f"{args.ref}  vs  {args.cand}")
        return 0
    if args.popup:
        metrics = popup_compare(ref, cand, th)
        print_table(metrics, "popup (informational)")
        return 0
    metrics = compare(ref, cand, th)
    print_table(metrics, f"{args.ref}  vs  {args.cand}")
    ok = passed(metrics)
    print("RESULT:", "PASS" if ok else "FAIL")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
