"""Standalone editorial SVG overview generator for Gojupa B1 benchmark reports."""

from __future__ import annotations

import html
import math
from typing import Any

# Gojupa editorial palette aligned with docs/architecture/charts/benchmark-guide.svg
BG = "#F7FAFC"
SURFACE = "#FFFFFF"
BAND = "#F1F5F8"
BORDER = "#D5DFE6"
INK = "#14253A"
INK_SEC = "#495F74"
TEAL = "#006E66"
TEAL_SOFT = "#E6F4F2"
BLUE = "#3455A3"
BLUE_SOFT = "#EAF0FA"
AMBER = "#B45309"
AMBER_SOFT = "#FEF3C7"
CRIMSON = "#B42318"
CRIMSON_SOFT = "#FEE4E2"

RUN_COLORS = [TEAL, BLUE, AMBER, "#6D28D9", "#0F766E"]
FONT_SANS = "Inter, -apple-system, BlinkMacSystemFont, sans-serif"
FONT_MONO = "ui-monospace, SFMono-Regular, Menlo, monospace"

WIDTH = 1200
HEIGHT = 960


def _esc(text: object) -> str:
    return html.escape(str(text), quote=True)


def _trunc(text: str, max_chars: int) -> str:
    if len(text) <= max_chars:
        return text
    return text[: max(1, max_chars - 1)] + "…"


def _fmt_ns(val: float | int | None) -> str:
    if val is None:
        return "—"
    if abs(val) >= 10_000:
        return f"{val:,.0f} ns"
    if abs(val) >= 100:
        return f"{val:.0f} ns"
    return f"{val:.1f} ns"


def _verdict_style(verdict: str) -> tuple[str, str]:
    low = verdict.lower()
    if "no issue" in low or "passed" in low:
        return TEAL_SOFT, TEAL
    if "investigate" in low or "violation" in low or "invalid" in low:
        return CRIMSON_SOFT, CRIMSON
    if "resolution" in low or "monitor" in low:
        return AMBER_SOFT, AMBER
    return BLUE_SOFT, BLUE


def _run_marker(cx: float, cy: float, idx: int, color: str) -> str:
    shape = idx % 3
    if shape == 0:
        return f'<circle cx="{cx:.1f}" cy="{cy:.1f}" r="4" fill="{color}" stroke="{SURFACE}" stroke-width="1"/>'
    if shape == 1:
        pts = f"{cx:.1f},{cy - 4.6:.1f} {cx + 4.6:.1f},{cy:.1f} {cx:.1f},{cy + 4.6:.1f} {cx - 4.6:.1f},{cy:.1f}"
        return f'<polygon points="{pts}" fill="{color}" stroke="{SURFACE}" stroke-width="1"/>'
    pts = f"{cx:.1f},{cy - 4.8:.1f} {cx + 4.5:.1f},{cy + 3.6:.1f} {cx - 4.5:.1f},{cy + 3.6:.1f}"
    return f'<polygon points="{pts}" fill="{color}" stroke="{SURFACE}" stroke-width="1"/>'


def _heat_color(val: float | None, vmin: float, vmax: float) -> str:
    if val is None or vmax <= vmin:
        return "#E2ECEB" if val is not None else BAND
    t = max(0.0, min(1.0, (val - vmin) / (vmax - vmin)))
    # Crisp light-teal -> teal -> deep-slate ramp (high contrast readability).
    stops = [
        (0.0, (232, 246, 242)),
        (0.5, (53, 154, 146)),
        (1.0, (20, 37, 58)),
    ]
    if t <= 0.5:
        u = t / 0.5
        c0, c1 = stops[0][1], stops[1][1]
    else:
        u = (t - 0.5) / 0.5
        c0, c1 = stops[1][1], stops[2][1]
    r = round(c0[0] + (c1[0] - c0[0]) * u)
    g = round(c0[1] + (c1[1] - c0[1]) * u)
    b = round(c0[2] + (c1[2] - c0[2]) * u)
    return f"#{r:02X}{g:02X}{b:02X}"


def _render_sweep_panel(
    cells: dict[str, dict[str, Any]], x0: float, y0: float, width: float
) -> list[str]:
    out: list[str] = []
    f_vals = [1, 4, 16, 64]
    l_vals = [1, 4, 16, 64]

    def _lookup(boundary: str, f: int, l_val: int) -> dict[str, Any] | None:
        for c in cells.values():
            if (
                c["group"] == "q2_sweep_grid"
                and c["boundary"] == boundary
                and c["variant"] == "exact"
                and c["side"] == "buy"
                and c["params"].get("F") == f
                and c["params"].get("L") == l_val
            ):
                return c
        return None

    def _cell_val(c: dict[str, Any] | None) -> tuple[float | None, str]:
        if c is None or c.get("missing"):
            return None, "missing"
        if c.get("resolution_limited"):
            return None, "res"
        p50 = c["across_runs"]["p50"]["median"]
        if p50 is not None:
            return float(p50), "p50"
        return None, "supp"

    grid_data: dict[str, dict[tuple[int, int], tuple[float | None, str]]] = {"book": {}, "exchange": {}}
    all_vals: list[float] = []
    for b in ("book", "exchange"):
        for f in f_vals:
            for lv in l_vals:
                if lv > f:
                    continue
                val, tag = _cell_val(_lookup(b, f, lv))
                grid_data[b][(f, lv)] = (val, tag)
                if val is not None:
                    all_vals.append(val)

    vmin = min(all_vals) if all_vals else 0.0
    vmax = max(all_vals) if all_vals else 1.0

    # Two side-by-side 4x4 mini heatmaps inside panel width (~452px).
    pad = 14
    hm_w = (width - pad * 3 - 42) / 2  # ~184px each
    cw = hm_w / 4.0
    ch = 38.0
    grid_y = y0 + 70

    out.append(
        f'<text x="{x0 + 16:.1f}" y="{y0 + 26:.1f}" font-family="{FONT_SANS}" '
        f'font-size="14" font-weight="700" fill="{INK}">03  Sweep preview (exact buy, shared scale)</text>'
    )
    out.append(
        f'<text x="{x0 + 16:.1f}" y="{y0 + 44:.1f}" font-family="{FONT_MONO}" '
        f'font-size="10.5" fill="{INK_SEC}">p50 median ns (P=128, N=1024); hatch = L &gt; F</text>'
    )

    for b_idx, boundary in enumerate(("book", "exchange")):
        hx = x0 + 38 + b_idx * (hm_w + pad + 18)
        label = "BOOK" if boundary == "book" else "EXCHANGE"
        out.append(
            f'<text x="{hx + hm_w / 2:.1f}" y="{grid_y - 10:.1f}" text-anchor="middle" '
            f'font-family="{FONT_MONO}" font-size="11" font-weight="700" fill="{TEAL if b_idx == 0 else BLUE}">{label}</text>'
        )
        for ci, lv in enumerate(l_vals):
            out.append(
                f'<text x="{hx + ci * cw + cw / 2:.1f}" y="{grid_y + 4 * ch + 16:.1f}" '
                f'text-anchor="middle" font-family="{FONT_MONO}" font-size="10" fill="{INK_SEC}">L{lv}</text>'
            )
        for ri, f in enumerate(f_vals):
            ry = grid_y + (3 - ri) * ch
            if b_idx == 0:
                out.append(
                    f'<text x="{hx - 8:.1f}" y="{ry + ch / 2 + 4:.1f}" text-anchor="end" '
                    f'font-family="{FONT_MONO}" font-size="10" fill="{INK_SEC}">F{f}</text>'
                )
            for ci, lv in enumerate(l_vals):
                rx = hx + ci * cw
                if lv > f:
                    out.append(
                        f'<rect x="{rx + 1:.1f}" y="{ry + 1:.1f}" width="{cw - 2:.1f}" '
                        f'height="{ch - 2:.1f}" fill="url(#hatch)" stroke="{BORDER}" stroke-width="1"/>'
                    )
                    continue
                val, tag = grid_data[boundary][(f, lv)]
                if val is None:
                    out.append(
                        f'<rect x="{rx + 1:.1f}" y="{ry + 1:.1f}" width="{cw - 2:.1f}" '
                        f'height="{ch - 2:.1f}" fill="{BAND}" stroke="{INK_SEC}" stroke-width="1" stroke-dasharray="3,2"/>'
                    )
                    txt = "MISS" if tag == "missing" else ("RES" if tag == "res" else "SUPP")
                    out.append(
                        f'<text x="{rx + cw / 2:.1f}" y="{ry + ch / 2 + 3.5:.1f}" text-anchor="middle" '
                        f'font-family="{FONT_MONO}" font-size="8.5" fill="{INK_SEC}">{txt}</text>'
                    )
                else:
                    fill = _heat_color(val, vmin, vmax)
                    norm = (val - vmin) / (vmax - vmin) if vmax > vmin else 0.0
                    tcol = SURFACE if norm > 0.56 else INK
                    label_val = f"{val:.0f}" if val >= 100 else f"{val:.1f}"
                    if tag == "bm":
                        label_val += "*"
                    out.append(
                        f'<rect x="{rx + 1:.1f}" y="{ry + 1:.1f}" width="{cw - 2:.1f}" '
                        f'height="{ch - 2:.1f}" fill="{fill}" stroke="{SURFACE}" stroke-width="1"/>'
                    )
                    out.append(
                        f'<text x="{rx + cw / 2:.1f}" y="{ry + ch / 2 + 3.5:.1f}" text-anchor="middle" '
                        f'font-family="{FONT_MONO}" font-size="9.5" font-weight="600" fill="{tcol}">{_esc(label_val)}</text>'
                    )

    # Shared color legend bar.
    leg_y = grid_y + 4 * ch + 38
    leg_x = x0 + 38
    leg_w = width - 76
    out.append(
        f'<rect x="{leg_x:.1f}" y="{leg_y:.1f}" width="{leg_w:.1f}" height="10" rx="2" '
        f'fill="url(#heatRamp)" stroke="{BORDER}" stroke-width="1"/>'
    )
    out.append(
        f'<text x="{leg_x:.1f}" y="{leg_y + 24:.1f}" font-family="{FONT_MONO}" font-size="9.5" fill="{INK_SEC}">'
        f'min {_fmt_ns(vmin)}</text>'
    )
    out.append(
        f'<text x="{leg_x + leg_w / 2:.1f}" y="{leg_y + 24:.1f}" text-anchor="middle" '
        f'font-family="{FONT_MONO}" font-size="9.5" fill="{INK_SEC}">p50 only (no batch mean mixed)</text>'
    )
    out.append(
        f'<text x="{leg_x + leg_w:.1f}" y="{leg_y + 24:.1f}" text-anchor="end" '
        f'font-family="{FONT_MONO}" font-size="9.5" fill="{INK_SEC}">max {_fmt_ns(vmax)}</text>'
    )
    out.append(
        f'<text x="{x0 + 16:.1f}" y="{leg_y + 44:.1f}" font-family="{FONT_SANS}" font-size="10" fill="{INK_SEC}">'
        'Dashed: RES = below clock gate (see batch mean in HTML); MISS/SUPP = missing or</text>'
    )
    out.append(
        f'<text x="{x0 + 16:.1f}" y="{leg_y + 57:.1f}" font-family="{FONT_SANS}" font-size="10" fill="{INK_SEC}">'
        'suppressed percentile. Open HTML for residual, sell sides &amp; companion batch means.</text>'
    )
    return out


def render_overview_svg(summary: dict[str, Any]) -> str:
    """Render deterministic standalone publication-grade overview.svg."""
    manifest = summary.get("manifest", {})
    host = manifest.get("host_env", {})
    run_kind = str(manifest.get("run_kind", "pilot"))
    completeness = str(manifest.get("completeness", "partial"))
    commit_full = str(manifest.get("production_baseline_commit", "unknown"))
    commit_short = commit_full[:7]
    timed_run_ids: list[str] = list(manifest.get("timed_run_ids", []))
    failed_runs = manifest.get("failed_runs", [])
    seed = manifest.get("seed", 42)
    alloc_sum = summary.get("allocations_summary", {})
    d080_ok = bool(alloc_sum.get("d080_passed")) and bool(alloc_sum.get("controls_passed"))
    stats_c = summary.get("stats_contract", {})
    res_ns = stats_c.get("max_clock_resolution_ns", 0)
    cfg = manifest.get("config", {})
    if cfg.get("sweep_samples") and cfg.get("sweep_samples") != cfg.get("samples"):
        sample_desc = f"{cfg.get('samples', 'var')} / {cfg.get('sweep_samples')} sweep samples"
    else:
        sample_desc = f"{cfg.get('samples', 'var')} samples/cell"

    cpu = str(host.get("cpu_brand") or host.get("machine") or "unknown CPU")
    os_name = str(host.get("os_version") or host.get("platform") or "unknown OS")

    is_pilot = run_kind != "full"
    kicker_text = "GOJUPA / B1.2 BENCHMARK" if is_pilot else "GOJUPA / B1.3 BENCHMARK"
    banner_text = "B1 PILOT · NOT THE B1.3 BASELINE" if is_pilot else "B1.3 BASELINE"
    banner_bg = AMBER_SOFT if is_pilot else TEAL_SOFT
    banner_fg = AMBER if is_pilot else TEAL
    d080_text = "D080 PASS" if d080_ok else "D080 FAIL"
    d080_bg = TEAL_SOFT if d080_ok else CRIMSON_SOFT
    d080_fg = TEAL if d080_ok else CRIMSON

    parts: list[str] = [
        f'<svg xmlns="http://www.w3.org/2000/svg" width="{WIDTH}" height="{HEIGHT}" '
        f'viewBox="0 0 {WIDTH} {HEIGHT}" role="img" aria-labelledby="b1-title b1-desc">',
        "<title id=\"b1-title\">Gojupa B1 Benchmark Overview</title>",
        "<desc id=\"b1-desc\">Summary of decision verdicts, paired deltas, Book vs Exchange sweep preview, and sustained throughput.</desc>",
        "<defs>",
        f'  <pattern id="hatch" width="8" height="8" patternUnits="userSpaceOnUse" patternTransform="rotate(45)">'
        f'<rect width="8" height="8" fill="{BAND}"/><line x1="0" y1="0" x2="0" y2="8" stroke="#CBD5E1" stroke-width="2.5"/></pattern>',
        '  <linearGradient id="heatRamp" x1="0%" y1="0%" x2="100%" y2="0%">'
        '<stop offset="0%" stop-color="#E8F6F2"/><stop offset="50%" stop-color="#359A92"/><stop offset="100%" stop-color="#14253A"/></linearGradient>',
        "</defs>",
        f'<rect x="0" y="0" width="{WIDTH}" height="{HEIGHT}" fill="{BG}"/>',
        # Top brand bar matching benchmark-guide.svg motif.
        f'<rect x="36" y="28" width="5" height="8" fill="{TEAL}"/>',
        f'<rect x="43" y="22" width="5" height="14" fill="{TEAL}"/>',
        f'<rect x="50" y="16" width="5" height="20" fill="{TEAL}"/>',
        f'<text x="66" y="34" font-family="{FONT_MONO}" font-size="13" font-weight="700" fill="{TEAL}">{kicker_text}</text>',
        # Prominent pilot/baseline pill.
        f'<rect x="752" y="13" width="290" height="28" rx="14" fill="{banner_bg}" stroke="{banner_fg}" stroke-width="1.2"/>',
        f'<text x="897" y="31.5" text-anchor="middle" font-family="{FONT_MONO}" font-size="11.5" font-weight="700" fill="{banner_fg}">{_esc(banner_text)}</text>',
        # D080 status badge.
        f'<rect x="1054" y="13" width="110" height="28" rx="14" fill="{d080_bg}" stroke="{d080_fg}" stroke-width="1.2"/>',
        f'<text x="1109" y="31.5" text-anchor="middle" font-family="{FONT_MONO}" font-size="11.5" font-weight="700" fill="{d080_fg}">{_esc(d080_text)}</text>',
        f'<rect x="36" y="50" width="{WIDTH - 72}" height="1.5" fill="{INK}"/>',
        # Title & metadata strip.
        f'<text x="36" y="84" font-family="{FONT_SANS}" font-size="26" font-weight="700" fill="{INK}">What makes an order expensive?</text>',
    ]

    meta_line = (
        f"prod {commit_short}  ·  {_trunc(cpu, 34)}  ·  {_trunc(os_name, 26)}  ·  "
        f"clk {res_ns} ns  ·  {_esc(sample_desc)}  ·  seed {seed}"
    )
    parts.append(
        f'<text x="36" y="106" font-family="{FONT_MONO}" font-size="11" fill="{INK_SEC}">{_esc(meta_line)}</text>'
    )
    runs_line = f"runs ({len(timed_run_ids)}): {', '.join(timed_run_ids)}"
    if completeness != "complete":
        runs_line += f"  ·  COMPLETENESS: {completeness.upper()}"
    if failed_runs:
        runs_line += f"  ·  FAILED: {len(failed_runs)}"
    parts.append(
        f'<text x="36" y="123" font-family="{FONT_MONO}" font-size="10.5" fill="{CRIMSON if completeness != "complete" or failed_runs else INK_SEC}">'
        f'{_esc(_trunc(runs_line, 128))}</text>'
    )

    # Section 01: 6 Decision Verdict cards (2 rows x 3 cols).
    parts.append(
        f'<text x="36" y="152" font-family="{FONT_SANS}" font-size="14" font-weight="700" fill="{INK}">'
        '01  Decision verdict summary (paired same-boundary evidence)</text>'
    )
    cards = summary.get("decision_cards", [])[:6]
    card_gap = 16
    card_w = (WIDTH - 72 - card_gap * 2) / 3.0  # 365.3 px
    card_h = 84.0
    for idx, card in enumerate(cards):
        col = idx % 3
        row = idx // 3
        cx = 36 + col * (card_w + card_gap)
        cy = 164 + row * (card_h + 12)
        vbg, vfg = _verdict_style(card.get("verdict", ""))
        parts.append(
            f'<rect x="{cx:.1f}" y="{cy:.1f}" width="{card_w:.1f}" height="{card_h:.1f}" rx="6" '
            f'fill="{SURFACE}" stroke="{BORDER}" stroke-width="1"/>'
        )
        parts.append(
            f'<text x="{cx + 12:.1f}" y="{cy + 22:.1f}" font-family="{FONT_MONO}" font-size="11" '
            f'font-weight="700" fill="{TEAL}">{_esc(card.get("question_num", ""))}</text>'
        )
        parts.append(
            f'<text x="{cx + 36:.1f}" y="{cy + 22:.1f}" font-family="{FONT_SANS}" font-size="12" '
            f'font-weight="700" fill="{INK}">{_esc(_trunc(card.get("title", ""), 34))}</text>'
        )
        verdict = _trunc(str(card.get("verdict", "")), 26)
        pill_w = min(card_w - 24, max(84, len(verdict) * 6.8 + 18))
        parts.append(
            f'<rect x="{cx + 12:.1f}" y="{cy + 32:.1f}" width="{pill_w:.1f}" height="20" rx="10" '
            f'fill="{vbg}" stroke="{vfg}" stroke-width="0.9"/>'
        )
        parts.append(
            f'<text x="{cx + 12 + pill_w / 2:.1f}" y="{cy + 45.5:.1f}" text-anchor="middle" '
            f'font-family="{FONT_MONO}" font-size="9.5" font-weight="700" fill="{vfg}">{_esc(verdict)}</text>'
        )
        parts.append(
            f'<text x="{cx + 12:.1f}" y="{cy + 69:.1f}" font-family="{FONT_MONO}" font-size="10" '
            f'fill="{INK_SEC}">{_esc(_trunc(str(card.get("metric_summary", "")), 48))}</text>'
        )

    # Section 02 (left): Top paired deltas dot plot.
    mid_y = 368.0
    mid_h = 376.0
    left_w = 656.0
    parts.append(
        f'<rect x="36" y="{mid_y:.1f}" width="{left_w:.1f}" height="{mid_h:.1f}" rx="6" '
        f'fill="{SURFACE}" stroke="{BORDER}" stroke-width="1"/>'
    )
    parts.append(
        f'<text x="52" y="{mid_y + 26:.1f}" font-family="{FONT_SANS}" font-size="14" font-weight="700" fill="{INK}">'
        '02  Top paired deltas (same boundary, within run)</text>'
    )
    parts.append(
        f'<text x="52" y="{mid_y + 44:.1f}" font-family="{FONT_MONO}" font-size="10.5" fill="{INK_SEC}">'
        'Dots = individual runs; bar = median delta; whisker = [min, max]</text>'
    )

    effects = [e for e in summary.get("ranked_effects", []) if e.get("median_delta") is not None][:10]
    plot_x0 = 286.0
    plot_x1 = 566.0
    plot_w = plot_x1 - plot_x0
    if effects:
        all_d: list[float] = [0.0]
        for e in effects:
            all_d.append(float(e["min_delta"]))
            all_d.append(float(e["max_delta"]))
        lo = min(all_d)
        hi = max(all_d)
        span = max(1.0, hi - lo)
        lo -= span * 0.08
        hi += span * 0.08
        to_x = lambda v: plot_x0 + (v - lo) / (hi - lo) * plot_w
        zx = to_x(0.0)
        parts.append(
            f'<line x1="{zx:.1f}" y1="{mid_y + 58:.1f}" x2="{zx:.1f}" y2="{mid_y + 336:.1f}" '
            f'stroke="{INK_SEC}" stroke-width="1" stroke-dasharray="3,3"/>'
        )
        for i, eff in enumerate(effects):
            ry = mid_y + 74 + i * 26
            if i % 2 == 1:
                parts.append(
                    f'<rect x="44" y="{ry - 12:.1f}" width="{left_w - 16:.1f}" height="24" fill="{BAND}"/>'
                )
            lbl = _trunc(eff["label"], 36)
            parts.append(
                f'<text x="52" y="{ry + 4:.1f}" font-family="{FONT_SANS}" font-size="10.5" fill="{INK}">{_esc(lbl)}</text>'
            )
            x_min = to_x(float(eff["min_delta"]))
            x_max = to_x(float(eff["max_delta"]))
            x_med = to_x(float(eff["median_delta"]))
            parts.append(
                f'<line x1="{x_min:.1f}" y1="{ry:.1f}" x2="{x_max:.1f}" y2="{ry:.1f}" '
                f'stroke="{INK_SEC}" stroke-width="1.8"/>'
            )
            for r_idx, d in enumerate(eff.get("per_run", [])):
                rx = to_x(float(d["delta"]))
                parts.append(_run_marker(rx, ry, r_idx, RUN_COLORS[r_idx % len(RUN_COLORS)]))
            med_col = TEAL if eff.get("direction_consistent") and eff.get("exceeds_run_spread") else INK_SEC
            parts.append(
                f'<line x1="{x_med:.1f}" y1="{ry - 7:.1f}" x2="{x_med:.1f}" y2="{ry + 7:.1f}" '
                f'stroke="{med_col}" stroke-width="2.4"/>'
            )
            parts.append(
                f'<text x="{left_w + 26:.1f}" y="{ry + 4:.1f}" text-anchor="end" '
                f'font-family="{FONT_MONO}" font-size="10" fill="{med_col}">{eff["median_delta"]:+.1f} ns</text>'
            )
        # X axis labels (avoid overlapping 0 ns when zero sits near an edge).
        if zx - plot_x0 >= 52:
            parts.append(
                f'<text x="{plot_x0:.1f}" y="{mid_y + 354:.1f}" font-family="{FONT_MONO}" font-size="9.5" fill="{INK_SEC}">{lo:+.0f}</text>'
            )
        parts.append(
            f'<text x="{zx:.1f}" y="{mid_y + 354:.1f}" text-anchor="middle" font-family="{FONT_MONO}" font-size="9.5" fill="{INK_SEC}">0 ns</text>'
        )
        if plot_x1 - zx >= 52:
            parts.append(
                f'<text x="{plot_x1:.1f}" y="{mid_y + 354:.1f}" text-anchor="end" font-family="{FONT_MONO}" font-size="9.5" fill="{INK_SEC}">{hi:+.0f} ns</text>'
            )
    else:
        parts.append(
            f'<text x="{36 + left_w / 2:.1f}" y="{mid_y + 190:.1f}" text-anchor="middle" '
            f'font-family="{FONT_SANS}" font-size="13" fill="{INK_SEC}">No resolved paired deltas available.</text>'
        )

    # Run legend inside dot plot bottom.
    lx = 52.0
    for r_idx, rid in enumerate(timed_run_ids[:5]):
        parts.append(_run_marker(lx + 4, mid_y + 362, r_idx, RUN_COLORS[r_idx % len(RUN_COLORS)]))
        parts.append(
            f'<text x="{lx + 13:.1f}" y="{mid_y + 365.5:.1f}" font-family="{FONT_MONO}" font-size="9.5" fill="{INK_SEC}">'
            f'{_esc(_trunc(rid, 14))}</text>'
        )
        lx += min(115, 22 + len(rid) * 6.2)

    # Section 03 (right): Sweep heatmap preview.
    right_x = 710.0
    right_w = WIDTH - 36 - right_x  # 454 px
    parts.append(
        f'<rect x="{right_x:.1f}" y="{mid_y:.1f}" width="{right_w:.1f}" height="{mid_h:.1f}" rx="6" '
        f'fill="{SURFACE}" stroke="{BORDER}" stroke-width="1"/>'
    )
    parts.extend(_render_sweep_panel(summary.get("cells", {}), right_x, mid_y, right_w))

    # Section 04 (bottom): Separate Sustained Throughput panel.
    bot_y = 762.0
    bot_h = 148.0
    parts.append(
        f'<rect x="36" y="{bot_y:.1f}" width="{WIDTH - 72}" height="{bot_h:.1f}" rx="6" '
        f'fill="{SURFACE}" stroke="{BORDER}" stroke-width="1"/>'
    )
    parts.append(
        f'<text x="52" y="{bot_y + 26:.1f}" font-family="{FONT_SANS}" font-size="14" font-weight="700" fill="{INK}">'
        '04  Sustained balanced-cycle throughput (separate from single-op latency)</text>'
    )
    sust = summary.get("sustained")
    if sust:
        parts.append(
            f'<text x="52" y="{bot_y + 45:.1f}" font-family="{FONT_MONO}" font-size="10.5" fill="{INK_SEC}">'
            f'per cycle: {sust["submissions_per_cycle"]} submissions · {sust["executions_per_cycle"]} executions · '
            f'{sust["fills_per_cycle"]} fills · {sust["trades_per_cycle"]} trades · '
            f'{sust["depth_updates_per_cycle"]} depth updates (includes sink.clear())</text>'
        )
        metrics = [
            ("SUBMISSIONS / SEC", sust["submissions_per_sec"], TEAL, "sub/s"),
            ("EXECUTIONS / SEC", sust["executions_per_sec"], BLUE, "exec/s"),
            ("TIME / CYCLE", sust["ns_per_cycle"], INK, "ns/cycle"),
        ]
        mw = (WIDTH - 104 - 36) / 3.0
        for mi, (title, stat, col, unit) in enumerate(metrics):
            mx = 52 + mi * (mw + 18)
            my = bot_y + 60
            parts.append(
                f'<rect x="{mx:.1f}" y="{my:.1f}" width="{mw:.1f}" height="74" rx="5" '
                f'fill="{BAND}" stroke="{BORDER}" stroke-width="0.8"/>'
            )
            parts.append(
                f'<text x="{mx + 14:.1f}" y="{my + 20:.1f}" font-family="{FONT_MONO}" font-size="10" '
                f'font-weight="700" fill="{col}">{title}</text>'
            )
            med = stat.get("median")
            val_txt = f"{med:,.0f} {unit}" if med is not None else "—"
            parts.append(
                f'<text x="{mx + 14:.1f}" y="{my + 45:.1f}" font-family="{FONT_MONO}" font-size="18" '
                f'font-weight="700" fill="{INK}">{_esc(val_txt)}</text>'
            )
            lo_v, hi_v = stat.get("min"), stat.get("max")
            rng = f"range [{lo_v:,.0f}, {hi_v:,.0f}]" if lo_v is not None and hi_v is not None else "—"
            parts.append(
                f'<text x="{mx + 14:.1f}" y="{my + 63:.1f}" font-family="{FONT_MONO}" font-size="10" '
                f'fill="{INK_SEC}">{_esc(rng)}</text>'
            )
    else:
        parts.append(
            f'<text x="52" y="{bot_y + 84:.1f}" font-family="{FONT_SANS}" font-size="13" fill="{INK_SEC}">'
            'Sustained throughput cell missing in this dataset.</text>'
        )

    # Editorial footer.
    parts.append(
        f'<rect x="36" y="926" width="{WIDTH - 72}" height="1" fill="{BORDER}"/>'
    )
    parts.append(
        f'<text x="36" y="944" font-family="{FONT_MONO}" font-size="10" fill="{INK_SEC}">'
        f'schema {summary.get("schema_version", "")} · nearest-rank gated percentiles (n*(1-p)&gt;=100) · '
        'never pooled across runs · 100% offline</text>'
    )
    parts.append(
        f'<text x="{WIDTH - 36}" y="944" text-anchor="end" font-family="{FONT_MONO}" font-size="10" fill="{TEAL}">'
        f'{_esc(str(manifest.get("artifact_id", "gojupa-b1")))}</text>'
    )
    parts.append("</svg>\n")
    return "\n".join(parts)
