"""100% offline, self-contained interactive HTML report generator for Gojupa B1."""

from __future__ import annotations

import html
import json
from typing import Any


def _safe_json_for_script(data: dict[str, Any]) -> str:
    """Serialize compact JSON safe for embedding inside a <script type='application/json'> tag."""
    raw = json.dumps(data, sort_keys=True, separators=(",", ":"))
    return raw.replace("</", "<\\/").replace("<!--", "<\\!--")


_CSS = r"""
:root {
  --bg: #f7fafc;
  --surface: #ffffff;
  --band: #f1f5f8;
  --border: #d5dfe6;
  --ink: #14253a;
  --ink-sec: #495f74;
  --teal: #006e66;
  --teal-soft: #e6f4f2;
  --blue: #3455a3;
  --blue-soft: #eaf0fa;
  --amber: #92400e;
  --amber-soft: #fef3c7;
  --crimson: #991b1b;
  --crimson-soft: #fee4e2;
  --mono: ui-monospace, SFMono-Regular, Menlo, Monaco, Consolas, monospace;
  --sans: Inter, -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, sans-serif;
}
*, *::before, *::after { box-sizing: border-box; }
html, body {
  margin: 0; padding: 0; background: var(--bg); color: var(--ink);
  font-family: var(--sans); font-size: 14px; line-height: 1.48;
  overflow-x: hidden;
}
a { color: var(--teal); }
code, pre, .mono { font-family: var(--mono); }
button, select, input {
  font-family: inherit; font-size: 13px; color: var(--ink);
}
:focus-visible {
  outline: 2.5px solid var(--blue);
  outline-offset: 2px;
}
.sr-only {
  position: absolute; width: 1px; height: 1px; padding: 0; margin: -1px;
  overflow: hidden; clip: rect(0,0,0,0); border: 0;
}
.pilot-banner {
  background: var(--amber-soft); color: var(--amber);
  border-bottom: 1px solid #f59e0b;
  padding: 8px 18px; font-family: var(--mono); font-size: 12px; font-weight: 700;
  display: flex; flex-wrap: wrap; gap: 10px; align-items: center; justify-content: space-between;
}
.pilot-banner.full { background: var(--teal-soft); color: var(--teal); border-color: var(--teal); }
.partial-banner {
  background: var(--crimson-soft); color: var(--crimson);
  border-bottom: 1px solid #f87171;
  padding: 8px 18px; font-family: var(--mono); font-size: 12px; font-weight: 700;
}
.container { max-width: 1320px; margin: 0 auto; padding: 16px 20px 44px; }
header.top {
  display: flex; flex-wrap: wrap; gap: 12px; justify-content: space-between; align-items: flex-end;
  padding-bottom: 14px; border-bottom: 1.5px solid var(--ink);
}
.brand-row {
  display: flex; align-items: center; gap: 8px;
  font-family: var(--mono); font-size: 12px; font-weight: 700; color: var(--teal);
  margin-bottom: 4px;
}
.bars { display: inline-flex; align-items: flex-end; gap: 2px; height: 16px; }
.bars span { display: inline-block; width: 4px; background: var(--teal); }
.bars span:nth-child(1) { height: 6px; }
.bars span:nth-child(2) { height: 11px; }
.bars span:nth-child(3) { height: 16px; }
h1 { margin: 0; font-size: 24px; letter-spacing: -0.02em; }
.subtitle { color: var(--ink-sec); font-size: 13px; margin-top: 2px; }
.badges { display: flex; flex-wrap: wrap; gap: 6px; }
.pill {
  display: inline-flex; align-items: center; gap: 4px; padding: 3px 9px;
  border-radius: 999px; font-family: var(--mono); font-size: 11px; font-weight: 700;
  border: 1px solid var(--border); background: var(--surface); color: var(--ink);
}
.pill.pass { background: var(--teal-soft); color: var(--teal); border-color: var(--teal); }
.pill.warn { background: var(--amber-soft); color: var(--amber); border-color: #d97706; }
.pill.fail { background: var(--crimson-soft); color: var(--crimson); border-color: #dc2626; }
.pill.info { background: var(--blue-soft); color: var(--blue); border-color: var(--blue); }
.meta-strip {
  display: flex; flex-wrap: wrap; gap: 8px 18px; margin-top: 10px; padding: 9px 12px;
  background: var(--surface); border: 1px solid var(--border); border-radius: 6px;
  font-family: var(--mono); font-size: 11.5px; color: var(--ink-sec);
}
.meta-strip strong { color: var(--ink); }
nav.tabs {
  display: flex; flex-wrap: wrap; gap: 4px; margin: 16px 0;
  border-bottom: 1.5px solid var(--border);
}
nav.tabs button[role="tab"] {
  background: transparent; border: 1px solid transparent; border-bottom: none;
  padding: 9px 15px; cursor: pointer; font-weight: 600; color: var(--ink-sec);
  border-radius: 6px 6px 0 0; position: relative; top: 1.5px;
}
nav.tabs button[role="tab"]:hover { color: var(--ink); background: var(--band); }
nav.tabs button[role="tab"][aria-selected="true"] {
  background: var(--surface); color: var(--teal);
  border-color: var(--border); border-bottom: 2px solid var(--surface);
}
.panel { display: none; }
.panel.active { display: block; }
.card {
  background: var(--surface); border: 1px solid var(--border); border-radius: 8px;
  padding: 16px; margin-bottom: 16px;
}
.card h2 { margin: 0 0 6px; font-size: 16px; }
.card h3 { margin: 0 0 6px; font-size: 14px; }
.card-desc { margin: 0 0 12px; color: var(--ink-sec); font-size: 12.5px; }
.kpi-grid {
  display: grid; grid-template-columns: repeat(auto-fit, minmax(175px, 1fr));
  gap: 10px; margin-bottom: 16px;
}
.kpi {
  background: var(--surface); border: 1px solid var(--border); border-radius: 8px;
  padding: 12px 14px;
}
.kpi-label { font-family: var(--mono); font-size: 10.5px; color: var(--ink-sec); text-transform: uppercase; }
.kpi-val { font-family: var(--mono); font-size: 20px; font-weight: 700; margin-top: 3px; }
.kpi-sub { font-size: 11px; color: var(--ink-sec); margin-top: 2px; }
.decision-grid {
  display: grid; grid-template-columns: repeat(auto-fit, minmax(300px, 1fr)); gap: 12px;
}
.dcard {
  background: var(--surface); border: 1px solid var(--border); border-radius: 8px;
  padding: 14px; display: flex; flex-direction: column; gap: 6px;
}
.dcard-head { display: flex; justify-content: space-between; gap: 8px; align-items: flex-start; }
.dcard-q { font-family: var(--mono); font-size: 11px; font-weight: 700; color: var(--teal); }
.dcard-title { font-weight: 700; font-size: 14px; }
.dcard-metric {
  font-family: var(--mono); font-size: 12px; background: var(--band);
  padding: 6px 8px; border-radius: 4px; color: var(--ink);
}
.dcard-meta { font-size: 12px; color: var(--ink-sec); }
.dcard-meta b { color: var(--ink); }
.controls {
  display: flex; flex-wrap: wrap; gap: 10px 14px; align-items: center; margin-bottom: 12px;
  padding: 10px 12px; background: var(--band); border: 1px solid var(--border); border-radius: 6px;
}
.controls label { display: inline-flex; align-items: center; gap: 6px; font-size: 12.5px; font-weight: 600; }
.controls select, .controls input[type="text"], .controls input[type="search"] {
  padding: 5px 8px; border: 1px solid var(--border); border-radius: 5px; background: var(--surface);
}
.btn {
  display: inline-flex; align-items: center; gap: 5px; padding: 6px 11px;
  border-radius: 5px; border: 1px solid var(--border); background: var(--surface);
  color: var(--ink); cursor: pointer; font-weight: 600; font-size: 12.5px;
}
.btn:hover { background: var(--band); }
.btn.primary { background: var(--teal); color: #fff; border-color: var(--teal); }
.btn.primary:hover { background: #005750; }
.btn.active { background: var(--blue-soft); color: var(--blue); border-color: var(--blue); }
.btn-group { display: inline-flex; gap: 4px; flex-wrap: wrap; }
.table-wrap { overflow-x: auto; -webkit-overflow-scrolling: touch; border: 1px solid var(--border); border-radius: 6px; }
table { width: 100%; border-collapse: collapse; font-size: 12.5px; min-width: 520px; }
th, td { padding: 7px 9px; text-align: left; border-bottom: 1px solid var(--border); vertical-align: top; }
th {
  background: var(--ink); color: #fff; font-family: var(--mono); font-size: 11px;
  text-transform: uppercase; letter-spacing: 0.02em; position: sticky; top: 0;
}
th.num, td.num { text-align: right; font-family: var(--mono); white-space: nowrap; }
tr:nth-child(even) td { background: #fafcfd; }
tr.highlight td { background: var(--amber-soft); }
th button.sort-btn {
  background: transparent; border: none; color: #fff; font: inherit; cursor: pointer; padding: 0;
}
.svg-wrap { overflow-x: auto; -webkit-overflow-scrolling: touch; }
svg.chart { display: block; max-width: 100%; height: auto; }
svg.chart.wide { min-width: 720px; }
svg.chart.medium { min-width: 460px; }
.sweep-grid { display: grid; grid-template-columns: repeat(auto-fit, minmax(290px, 1fr)); gap: 16px; }
.hm-table { min-width: 0; width: 100%; table-layout: fixed; border-collapse: separate; border-spacing: 4px; }
.hm-table th {
  background: transparent; color: var(--ink-sec); position: static; text-align: center;
  padding: 3px; font-size: 11px;
}
.hm-cell {
  height: 58px; border-radius: 5px; text-align: center; vertical-align: middle;
  font-family: var(--mono); font-size: 11.5px; border: 1px solid var(--border);
  cursor: pointer; padding: 4px; transition: transform 0.08s ease;
}
.hm-cell:hover, .hm-cell:focus-visible { outline: 2px solid var(--blue); outline-offset: 1px; }
.hm-cell.impossible {
  background: repeating-linear-gradient(45deg, #f1f5f8, #f1f5f8 5px, #dce5ec 5px, #dce5ec 10px);
  color: var(--ink-sec); cursor: default; font-size: 10px;
}
.hm-cell.missing {
  background: var(--band); border: 1.5px dashed var(--ink-sec); color: var(--ink-sec);
  font-size: 10px;
}
.hm-cell.suppressed {
  background: #f8fafc; border: 1.5px dashed var(--amber); color: var(--amber);
  font-size: 10px;
}
.hm-cell.selected { box-shadow: 0 0 0 2.5px var(--ink); }
.hm-val { font-weight: 700; display: block; }
.hm-sub { font-size: 9.5px; opacity: 0.88; display: block; }
.legend-bar {
  height: 12px; border-radius: 3px; border: 1px solid var(--border); margin: 8px 0 4px;
  background: linear-gradient(90deg, #e8f6f2 0%, #359a92 50%, #14253a 100%);
}
.legend-bar.div {
  background: linear-gradient(90deg, #3455a3 0%, #f1f5f8 50%, #b42318 100%);
}
.legend-labels { display: flex; justify-content: space-between; font-family: var(--mono); font-size: 11px; color: var(--ink-sec); }
.notice {
  border-left: 4px solid var(--teal); background: var(--teal-soft);
  padding: 10px 12px; border-radius: 4px; font-size: 12.5px; margin-bottom: 12px;
}
.notice.warn { border-color: #d97706; background: var(--amber-soft); color: var(--amber); }
.notice.fail { border-color: #dc2626; background: var(--crimson-soft); color: var(--crimson); }
.split-2 { display: grid; grid-template-columns: repeat(auto-fit, minmax(300px, 1fr)); gap: 16px; }
pre.cmd {
  background: var(--ink); color: #f1f5f8; padding: 10px 12px; border-radius: 6px;
  overflow-x: auto; font-size: 11.5px; line-height: 1.5; margin: 6px 0;
}
.kv-grid {
  display: grid; grid-template-columns: repeat(auto-fit, minmax(220px, 1fr)); gap: 8px;
}
.kv { background: var(--band); border: 1px solid var(--border); border-radius: 5px; padding: 8px 10px; }
.kv .k { font-family: var(--mono); font-size: 10px; color: var(--ink-sec); text-transform: uppercase; }
.kv .v { font-family: var(--mono); font-size: 12px; word-break: break-all; margin-top: 2px; }
.tooltip {
  position: fixed; pointer-events: none; z-index: 999; max-width: 300px;
  background: var(--ink); color: #fff; padding: 8px 10px; border-radius: 6px;
  font-family: var(--mono); font-size: 11px; line-height: 1.4;
  box-shadow: 0 6px 18px rgba(20,37,58,0.22); display: none;
}
.chip-row { display: flex; flex-wrap: wrap; gap: 6px; margin-bottom: 10px; }
.legend-inline { display: flex; flex-wrap: wrap; gap: 10px 16px; font-family: var(--mono); font-size: 11px; margin: 6px 0; }
.run-toggle { display: inline-flex; align-items: center; gap: 5px; cursor: pointer; }
.swatch { display: inline-block; width: 11px; height: 11px; border-radius: 2px; }
footer.foot {
  margin-top: 24px; padding-top: 12px; border-top: 1px solid var(--border);
  font-family: var(--mono); font-size: 11px; color: var(--ink-sec);
  display: flex; flex-wrap: wrap; gap: 10px; justify-content: space-between;
}
@media (max-width: 640px) {
  .container { padding: 12px 12px 32px; }
  h1 { font-size: 20px; }
  nav.tabs button[role="tab"] { padding: 7px 10px; font-size: 12px; }
  .hm-cell { height: 48px; font-size: 10px; }
  .decision-grid, .sweep-grid, .split-2 { grid-template-columns: 1fr; }
}
"""

_JS = r"""
(function () {
  "use strict";
  const DATA = JSON.parse(document.getElementById("b1-report-data").textContent);
  const RUN_IDS = DATA.manifest.timed_run_ids || [];
  const RUN_COLORS = ["#006e66", "#3455a3", "#b45309", "#6d28d9", "#0f766e"];
  const RUN_DASHES = ["", "6,3", "2,3", "8,3,2,3", "4,2"];
  const CELLS = DATA.cells || {};
  const CELL_IDS = Object.keys(CELLS).sort();

  const state = {
    tab: "overview",
    overviewBoundary: "all",
    effectSort: { col: "abs_delta", dir: -1 },
    sweepMetric: "p50",
    sweepMode: "exact",
    sweepSide: "buy",
    sweepScale: "common",
    selectedSweepKey: "4:4",
    tailCellId: "",
    tailRuns: new Set(RUN_IDS),
    tailGroup: "all",
    tailSearch: "",
    allocSort: { col: "alloc", dir: -1 },
    reproCellId: "",
    reproGroup: "all",
    reproBoundary: "all",
    reproSearch: "",
  };

  function pickDefaultTailCell() {
    const preferred = [
      "q2_sweep_grid__exchange__exact__buy__F=64_L=16",
      "q2_sweep_grid__book__exact__buy__F=64_L=16",
      "q2_sweep_grid__book__exact__buy__F=16_L=4",
    ];
    for (const id of preferred) { if (CELLS[id]) return id; }
    for (const id of CELL_IDS) { if (CELLS[id].effective_mode === "single_op") return id; }
    return CELL_IDS[0] || "";
  }
  state.tailCellId = pickDefaultTailCell();
  state.reproCellId = state.tailCellId;

  function el(tag, attrs, children) {
    const node = document.createElement(tag);
    if (attrs) {
      for (const [k, v] of Object.entries(attrs)) {
        if (k === "class") node.className = v;
        else if (k === "text") node.textContent = String(v);
        else if (k.startsWith("on") && typeof v === "function") node.addEventListener(k.slice(2), v);
        else if (v !== null && v !== undefined) node.setAttribute(k, String(v));
      }
    }
    if (children) {
      for (const ch of children) {
        if (ch === null || ch === undefined) continue;
        node.appendChild(typeof ch === "string" ? document.createTextNode(ch) : ch);
      }
    }
    return node;
  }

  function svgEl(tag, attrs, children) {
    const node = document.createElementNS("http://www.w3.org/2000/svg", tag);
    if (attrs) {
      for (const [k, v] of Object.entries(attrs)) {
        if (k === "text") node.textContent = String(v);
        else if (v !== null && v !== undefined) node.setAttribute(k, String(v));
      }
    }
    if (children) {
      for (const ch of children) {
        if (ch) node.appendChild(ch);
      }
    }
    return node;
  }

  const tip = document.getElementById("tooltip");
  function showTip(evt, lines) {
    tip.textContent = "";
    lines.forEach((ln, i) => {
      if (i > 0) tip.appendChild(document.createElement("br"));
      tip.appendChild(document.createTextNode(ln));
    });
    tip.style.display = "block";
    const x = Math.min(window.innerWidth - 320, (evt.clientX || 20) + 14);
    const y = Math.min(window.innerHeight - 140, (evt.clientY || 20) + 14);
    tip.style.left = Math.max(8, x) + "px";
    tip.style.top = Math.max(8, y) + "px";
  }
  function hideTip() { tip.style.display = "none"; }

  function fmtNs(v, digits) {
    if (v === null || v === undefined || Number.isNaN(Number(v))) return "—";
    const n = Number(v);
    if (digits !== undefined) return n.toFixed(digits) + " ns";
    if (Math.abs(n) >= 10000) return Math.round(n).toLocaleString() + " ns";
    if (Math.abs(n) >= 100) return Math.round(n) + " ns";
    return n.toFixed(1) + " ns";
  }
  function fmtSignedNs(v) {
    if (v === null || v === undefined) return "—";
    const n = Number(v);
    return (n >= 0 ? "+" : "") + n.toFixed(1) + " ns";
  }
  function verdictPillClass(verdict) {
    const low = String(verdict || "").toLowerCase();
    if (low.includes("no issue") || low.includes("pass")) return "pill pass";
    if (low.includes("investigate") || low.includes("violation") || low.includes("invalid")) return "pill fail";
    if (low.includes("resolution") || low.includes("monitor")) return "pill warn";
    return "pill info";
  }

  function runShape(cx, cy, idx, color, label) {
    const shape = idx % 3;
    let node;
    if (shape === 0) {
      node = svgEl("circle", { cx, cy, r: 4.3, fill: color, stroke: "#fff", "stroke-width": 1 });
    } else if (shape === 1) {
      const pts = `${cx},${cy - 5} ${cx + 5},${cy} ${cx},${cy + 5} ${cx - 5},${cy}`;
      node = svgEl("polygon", { points: pts, fill: color, stroke: "#fff", "stroke-width": 1 });
    } else {
      const pts = `${cx},${cy - 5.2} ${cx + 4.8},${cy + 3.8} ${cx - 4.8},${cy + 3.8}`;
      node = svgEl("polygon", { points: pts, fill: color, stroke: "#fff", "stroke-width": 1 });
    }
    if (label) node.setAttribute("aria-label", label);
    return node;
  }

  function copyText(text, btn) {
    const done = () => {
      if (!btn) return;
      const orig = btn.textContent;
      btn.textContent = "Copied!";
      setTimeout(() => { btn.textContent = orig; }, 1200);
    };
    if (navigator.clipboard && window.isSecureContext) {
      navigator.clipboard.writeText(text).then(done).catch(() => fallbackCopy(text, done));
    } else {
      fallbackCopy(text, done);
    }
  }
  function fallbackCopy(text, done) {
    const ta = document.createElement("textarea");
    ta.value = text;
    ta.style.position = "fixed";
    ta.style.opacity = "0";
    document.body.appendChild(ta);
    ta.select();
    try { document.execCommand("copy"); } catch (_e) {}
    document.body.removeChild(ta);
    done();
  }

  // Tab switching with ARIA keyboard navigation.
  const tabButtons = Array.from(document.querySelectorAll('button[role="tab"]'));
  function switchTab(name, focusBtn) {
    state.tab = name;
    for (const btn of tabButtons) {
      const active = btn.dataset.tab === name;
      btn.setAttribute("aria-selected", active ? "true" : "false");
      btn.tabIndex = active ? 0 : -1;
      if (active && focusBtn) btn.focus();
    }
    for (const p of document.querySelectorAll(".panel")) {
      p.classList.toggle("active", p.id === "panel-" + name);
    }
    if (name === "overview") renderOverview();
    else if (name === "sweep") renderSweep();
    else if (name === "tail") renderTail();
    else if (name === "memory") renderMemory();
    else if (name === "repro") renderRepro();
  }
  tabButtons.forEach((btn, i) => {
    btn.addEventListener("click", () => switchTab(btn.dataset.tab, false));
    btn.addEventListener("keydown", (e) => {
      if (e.key === "ArrowRight") { e.preventDefault(); switchTab(tabButtons[(i + 1) % tabButtons.length].dataset.tab, true); }
      else if (e.key === "ArrowLeft") { e.preventDefault(); switchTab(tabButtons[(i - 1 + tabButtons.length) % tabButtons.length].dataset.tab, true); }
      else if (e.key === "Home") { e.preventDefault(); switchTab(tabButtons[0].dataset.tab, true); }
      else if (e.key === "End") { e.preventDefault(); switchTab(tabButtons[tabButtons.length - 1].dataset.tab, true); }
    });
  });

  function renderOverview() {
    const root = document.getElementById("panel-overview");
    root.textContent = "";

    const sc = DATA.stats_contract || {};
    const vs = DATA.validation_summary || {};
    const as = DATA.allocations_summary || {};
    const sust = DATA.sustained;
    const d080Rows = as.d080_matrix || [];
    const d080Pass = d080Rows.filter(r => r.alloc_calls_per_op === 0).length;

    const kpis = [
      ["Timed runs", `${RUN_IDS.length}`, (DATA.manifest.failed_runs || []).length ? `${DATA.manifest.failed_runs.length} failed` : "0 failed runs"],
      ["Cells measured", `${CELL_IDS.filter(id => !CELLS[id].missing).length} / ${DATA.manifest.expected_cell_count || CELL_IDS.length}`, `${(sc.missing_cells || []).length} missing · ${(sc.resolution_limited_cells || []).length} res-limited`],
      ["Clock resolution", `${sc.max_clock_resolution_ns} ns`, `5× gate = ${sc.resolution_threshold_ns} ns`],
      ["Oracle validation", vs.passed ? "PASS" : "FAIL", `${vs.oracle_checks_passed ?? "?"} / ${vs.oracle_checks_total ?? "?"} checks`],
      ["D080 ladder allocs", `${d080Pass} / ${d080Rows.length}`, as.d080_passed && as.controls_passed ? "0 new allocs verified" : "check Memory tab"],
      ["Sustained throughput", sust && sust.submissions_per_sec.median !== null ? `${Math.round(sust.submissions_per_sec.median).toLocaleString()} sub/s` : "—", "separate balanced cycle"],
    ];
    const kpiGrid = el("div", { class: "kpi-grid" }, kpis.map(([lbl, val, sub]) =>
      el("div", { class: "kpi" }, [
        el("div", { class: "kpi-label", text: lbl }),
        el("div", { class: "kpi-val", text: val }),
        el("div", { class: "kpi-sub", text: sub }),
      ])
    ));
    root.appendChild(kpiGrid);

    // 6 Decision Cards.
    const dcCard = el("div", { class: "card" }, [
      el("h2", { text: "Six benchmark decisions" }),
      el("p", { class: "card-desc", text: "Each verdict reflects measured paired deltas at the same boundary within independent process runs. Pilot output guides B1.3 rather than serving as the final baseline." }),
      el("div", { class: "decision-grid" }, (DATA.decision_cards || []).map(c =>
        el("article", { class: "dcard" }, [
          el("div", { class: "dcard-head" }, [
            el("div", {}, [
              el("div", { class: "dcard-q", text: c.question_num }),
              el("div", { class: "dcard-title", text: c.title }),
            ]),
            el("span", { class: verdictPillClass(c.verdict), text: c.verdict }),
          ]),
          el("div", { class: "dcard-metric", text: c.metric_summary }),
          el("div", { class: "dcard-meta" }, [el("b", { text: "Evidence: " }), c.evidence]),
          el("div", { class: "dcard-meta" }, [el("b", { text: "Confounder: " }), c.confounder]),
          el("div", { class: "dcard-meta" }, [el("b", { text: "Next experiment: " }), c.next_experiment]),
        ])
      )),
    ]);
    root.appendChild(dcCard);

    // Paired dot plot card with boundary filter.
    const allEffects = DATA.ranked_effects || [];
    const filtered = state.overviewBoundary === "all"
      ? allEffects
      : allEffects.filter(e => e.boundary === state.overviewBoundary);
    const topPlot = filtered.slice(0, 14);

    const bSel = el("select", { "aria-label": "Filter paired deltas by boundary", onchange: (e) => { state.overviewBoundary = e.target.value; renderOverview(); } },
      ["all", "ladder", "book", "exchange", "observation"].map(b =>
        el("option", { value: b, selected: state.overviewBoundary === b ? "selected" : null, text: b === "all" ? "All boundaries" : b })
      )
    );

    const dotCard = el("div", { class: "card" }, [
      el("h2", { text: "Paired effects dot plot (same boundary, within run)" }),
      el("p", { class: "card-desc", text: "Each dot is one independent process run's delta (B − A). Never subtracts percentiles across boundaries or pools runs. Whisker shows [min, max]; vertical bar shows median." }),
      el("div", { class: "controls" }, [
        el("label", {}, ["Boundary:", bSel]),
        el("div", { class: "legend-inline" }, RUN_IDS.map((rid, idx) =>
          el("span", { class: "run-toggle" }, [
            el("span", { class: "swatch", style: `background:${RUN_COLORS[idx % RUN_COLORS.length]}` }),
            rid,
          ])
        )),
      ]),
    ]);

    if (topPlot.length > 0) {
      const W = 940, rowH = 29, padTop = 30, padBot = 36, labelW = 310, valW = 105;
      const plotX0 = labelW, plotX1 = W - valW;
      const H = padTop + topPlot.length * rowH + padBot;
      let lo = 0, hi = 0;
      for (const e of topPlot) {
        if (e.min_delta < lo) lo = e.min_delta;
        if (e.max_delta > hi) hi = e.max_delta;
      }
      const span = Math.max(1, hi - lo);
      lo -= span * 0.08; hi += span * 0.08;
      const toX = v => plotX0 + ((v - lo) / (hi - lo)) * (plotX1 - plotX0);
      const zx = toX(0);
      const svg = svgEl("svg", { class: "chart wide", viewBox: `0 0 ${W} ${H}`, width: W, height: H, role: "img", "aria-label": "Paired deltas dot plot" });
      svg.appendChild(svgEl("line", { x1: zx, y1: padTop - 8, x2: zx, y2: H - padBot + 4, stroke: "#495f74", "stroke-dasharray": "4,3", "stroke-width": 1.2 }));
      topPlot.forEach((e, i) => {
        const cy = padTop + i * rowH + rowH / 2;
        if (i % 2 === 1) svg.appendChild(svgEl("rect", { x: 0, y: cy - rowH / 2, width: W, height: rowH, fill: "#f1f5f8" }));
        svg.appendChild(svgEl("text", { x: 8, y: cy + 4, "font-size": 11.5, fill: "#14253a", text: e.label.length > 44 ? e.label.slice(0, 43) + "…" : e.label }));
        const g = svgEl("g", { tabindex: 0, role: "img", "aria-label": `${e.label}: median ${fmtSignedNs(e.median_delta)}` });
        g.addEventListener("mousemove", (evt) => showTip(evt, [
          e.label,
          `metric: ${e.metric} @ ${e.boundary}`,
          `median: ${fmtSignedNs(e.median_delta)} [${fmtSignedNs(e.min_delta)}, ${fmtSignedNs(e.max_delta)}]`,
          `dir consistent: ${e.direction_consistent} · > spread: ${e.exceeds_run_spread}`,
          ...e.per_run.map(r => `${r.run_id}: ${fmtSignedNs(r.delta)} (A=${r.a}, B=${r.b})`),
        ]));
        g.addEventListener("mouseleave", hideTip);
        g.addEventListener("blur", hideTip);
        g.addEventListener("focus", (evt) => showTip(evt, [`${e.label}: median ${fmtSignedNs(e.median_delta)}`]));
        g.appendChild(svgEl("line", { x1: toX(e.min_delta), y1: cy, x2: toX(e.max_delta), y2: cy, stroke: "#495f74", "stroke-width": 2 }));
        e.per_run.forEach((r, ri) => {
          g.appendChild(runShape(toX(r.delta), cy, ri, RUN_COLORS[ri % RUN_COLORS.length], r.run_id));
        });
        const medCol = e.direction_consistent && e.exceeds_run_spread ? "#006e66" : "#495f74";
        g.appendChild(svgEl("line", { x1: toX(e.median_delta), y1: cy - 8, x2: toX(e.median_delta), y2: cy + 8, stroke: medCol, "stroke-width": 2.6 }));
        svg.appendChild(g);
        svg.appendChild(svgEl("text", { x: W - 8, y: cy + 4, "text-anchor": "end", "font-family": "ui-monospace, monospace", "font-size": 11, fill: medCol, text: fmtSignedNs(e.median_delta) }));
      });
      if (zx - plotX0 >= 58) {
        svg.appendChild(svgEl("text", { x: plotX0, y: H - 10, "font-family": "ui-monospace, monospace", "font-size": 10.5, fill: "#495f74", text: `${lo.toFixed(0)} ns` }));
      }
      svg.appendChild(svgEl("text", { x: zx, y: H - 10, "text-anchor": "middle", "font-family": "ui-monospace, monospace", "font-size": 10.5, fill: "#495f74", text: "0 ns" }));
      if (plotX1 - zx >= 58) {
        svg.appendChild(svgEl("text", { x: plotX1, y: H - 10, "text-anchor": "end", "font-family": "ui-monospace, monospace", "font-size": 10.5, fill: "#495f74", text: `${hi.toFixed(0)} ns` }));
      }
      dotCard.appendChild(el("div", { class: "svg-wrap" }, [svg]));
    } else {
      dotCard.appendChild(el("div", { class: "notice", text: "No paired deltas match this boundary filter." }));
    }
    root.appendChild(dotCard);

    // Separate sustained throughput card.
    const sustCard = el("div", { class: "card" }, [
      el("h2", { text: "Sustained throughput (separate balanced cycle)" }),
      el("p", { class: "card-desc", text: "66 submissions, 64 executions, 128 fills, 64 trades, and 72 depth updates per cycle from empty book, including sink.clear() once per cycle. Never pooled with single-op latency." }),
    ]);
    if (sust) {
      const sRows = RUN_IDS.map((rid) => {
        const r = (sust.per_run || {})[rid];
        if (!r) return el("tr", {}, [el("td", { text: rid }), el("td", { colspan: 5, text: "missing" })]);
        return el("tr", {}, [
          el("td", { class: "mono", text: rid }),
          el("td", { class: "num", text: `${r.cycles_per_batch} × ${r.batch_count}` }),
          el("td", { class: "num", text: Math.round(r.submissions_per_sec).toLocaleString() }),
          el("td", { class: "num", text: Math.round(r.executions_per_sec).toLocaleString() }),
          el("td", { class: "num", text: Math.round(r.ns_per_cycle).toLocaleString() }),
          el("td", { class: "num", text: `${(r.total_elapsed_ns / 1e9).toFixed(3)} s` }),
        ]);
      });
      sustCard.appendChild(el("div", { class: "table-wrap" }, [
        el("table", {}, [
          el("thead", {}, [el("tr", {}, [
            el("th", { text: "Run ID" }),
            el("th", { class: "num", text: "Cycles/batch × batches" }),
            el("th", { class: "num", text: "Submissions/s" }),
            el("th", { class: "num", text: "Executions/s" }),
            el("th", { class: "num", text: "ns/cycle" }),
            el("th", { class: "num", text: "Total timed" }),
          ])]),
          el("tbody", {}, sRows),
        ]),
      ]));
    } else {
      sustCard.appendChild(el("div", { class: "notice warn", text: "Sustained throughput cell is missing in this dataset." }));
    }
    root.appendChild(sustCard);

    // Ranked effects table (accessible table alternative + sortable).
    const sortedEffects = filtered.slice().sort((a, b) => {
      const { col, dir } = state.effectSort;
      if (col === "abs_delta") return (Math.abs(a.median_delta || 0) - Math.abs(b.median_delta || 0)) * dir;
      if (col === "delta") return ((a.median_delta || 0) - (b.median_delta || 0)) * dir;
      return String(a[col] || "").localeCompare(String(b[col] || "")) * dir;
    });
    const sortHdr = (label, col, cls) => el("th", { class: cls || "" }, [
      el("button", { class: "sort-btn", text: label + (state.effectSort.col === col ? (state.effectSort.dir > 0 ? " ▲" : " ▼") : ""), onclick: () => {
        state.effectSort = { col, dir: state.effectSort.col === col ? -state.effectSort.dir : -1 };
        renderOverview();
      }}),
    ]);
    root.appendChild(el("div", { class: "card" }, [
      el("h2", { text: "Ranked paired effects table" }),
      el("div", { class: "table-wrap" }, [
        el("table", {}, [
          el("thead", {}, [el("tr", {}, [
            sortHdr("Comparison", "label"),
            sortHdr("Boundary", "boundary"),
            sortHdr("Metric", "metric"),
            sortHdr("Median Δ", "abs_delta", "num"),
            el("th", { class: "num", text: "Range [min, max]" }),
            el("th", { text: "Consistent?" }),
            el("th", { text: "> Spread?" }),
            el("th", { text: "Confounder / Next step" }),
          ])]),
          el("tbody", {}, sortedEffects.slice(0, 40).map(e =>
            el("tr", {}, [
              el("td", { text: e.label }),
              el("td", { class: "mono", text: e.boundary }),
              el("td", { class: "mono", text: e.metric }),
              el("td", { class: "num", text: fmtSignedNs(e.median_delta) }),
              el("td", { class: "num", text: `[${fmtSignedNs(e.min_delta)}, ${fmtSignedNs(e.max_delta)}]` }),
              el("td", { text: e.direction_consistent ? "Yes" : "No" }),
              el("td", { text: e.exceeds_run_spread ? "Yes" : "No" }),
              el("td", { text: e.confounder }),
            ])
          )),
        ]),
      ]),
    ]));
  }

  function findSweepCell(boundary, variant, side, f, l) {
    for (const id of CELL_IDS) {
      const c = CELLS[id];
      if (c.group === "q2_sweep_grid" && c.boundary === boundary && c.variant === variant && c.side === side && c.params.F === f && c.params.L === l) {
        return c;
      }
    }
    return null;
  }

  function getCellMetricValue(cell, metric) {
    if (!cell || cell.missing) return { val: null, status: "missing", reason: "cell missing" };
    if (metric === "batch_mean_ns") {
      const m = cell.across_runs.batch_mean_ns.median;
      return m !== null ? { val: m, status: "ok", reason: "" } : { val: null, status: "suppressed", reason: "no batched_mean series" };
    }
    if (cell.resolution_limited) {
      return { val: null, status: "suppressed", reason: `resolution-limited: ${cell.resolution_reason}` };
    }
    const ar = cell.across_runs[metric];
    if (!ar || ar.median === null) {
      const firstRun = cell.per_run[RUN_IDS.find(r => cell.per_run[r])];
      const reason = firstRun && firstRun.percentiles.suppressed ? firstRun.percentiles.suppressed[metric] : "insufficient tail samples";
      return { val: null, status: "suppressed", reason: reason || "suppressed" };
    }
    return { val: ar.median, status: "ok", reason: "" };
  }

  function heatColor(val, vmin, vmax, diverging) {
    if (diverging) {
      const maxAbs = Math.max(Math.abs(vmin), Math.abs(vmax), 1e-6);
      const t = Math.max(-1, Math.min(1, val / maxAbs));
      let r, g, b;
      if (t >= 0) {
        r = Math.round(241 + (180 - 241) * t); g = Math.round(245 + (35 - 245) * t); b = Math.round(248 + (24 - 248) * t);
      } else {
        const u = -t;
        r = Math.round(241 + (52 - 241) * u); g = Math.round(245 + (85 - 245) * u); b = Math.round(248 + (163 - 248) * u);
      }
      return { bg: `rgb(${r},${g},${b})`, fg: Math.abs(t) > 0.62 ? "#fff" : "#14253a" };
    }
    const t = vmax > vmin ? Math.max(0, Math.min(1, (val - vmin) / (vmax - vmin))) : 0;
    let r, g, b;
    if (t <= 0.5) {
      const u = t / 0.5;
      r = Math.round(232 + (53 - 232) * u); g = Math.round(246 + (154 - 246) * u); b = Math.round(242 + (146 - 242) * u);
    } else {
      const u = (t - 0.5) / 0.5;
      r = Math.round(53 + (20 - 53) * u); g = Math.round(154 + (37 - 154) * u); b = Math.round(146 + (58 - 146) * u);
    }
    return { bg: `rgb(${r},${g},${b})`, fg: t > 0.55 ? "#fff" : "#14253a" };
  }

  function renderSweep() {
    const root = document.getElementById("panel-sweep");
    root.textContent = "";
    const fVals = [1, 4, 16, 64];
    const lVals = [1, 4, 16, 64];

    const metricSel = el("select", { "aria-label": "Percentile or metric", onchange: (e) => { state.sweepMetric = e.target.value; renderSweep(); } }, [
      ["p50", "p50 (need n>=200)"],
      ["p95", "p95 (need n>=2,000)"],
      ["p99", "p99 (need n>=10,000)"],
      ["p99_9", "p99.9 (need n>=100,000)"],
      ["raw_max", "Raw max (always kept)"],
      ["batch_mean_ns", "Batch mean (fallback)"],
    ].map(([v, t]) => el("option", { value: v, selected: state.sweepMetric === v ? "selected" : null, text: t })));

    const modeBtns = el("div", { class: "btn-group", role: "group", "aria-label": "Sweep mode" }, [
      ["exact", "Exact"], ["residual", "Residual"], ["delta", "Residual − Exact Δ"]
    ].map(([v, t]) => el("button", { class: "btn" + (state.sweepMode === v ? " active" : ""), text: t, onclick: () => { state.sweepMode = v; renderSweep(); } })));

    const sideBtns = el("div", { class: "btn-group", role: "group", "aria-label": "Side" }, [
      ["buy", "Buy"], ["sell", "Sell"]
    ].map(([v, t]) => el("button", { class: "btn" + (state.sweepSide === v ? " active" : ""), text: t, onclick: () => { state.sweepSide = v; renderSweep(); } })));

    const scaleBtns = el("div", { class: "btn-group", role: "group", "aria-label": "Color scale" }, [
      ["common", "Common scale"], ["per_boundary", "Per-boundary scale"]
    ].map(([v, t]) => el("button", { class: "btn" + (state.sweepScale === v ? " active" : ""), text: t, onclick: () => { state.sweepScale = v; renderSweep(); } })));

    const card = el("div", { class: "card" }, [
      el("h2", { text: "Book vs Exchange F × L Sweep Explorer" }),
      el("p", { class: "card-desc", text: "Aligned grids hold P=128 occupied prices and N=1,024 resting orders. Diagonal hatch marks mathematically impossible L > F cells; dashed borders mark missing or unsupported percentiles. Never subtracts Book from Exchange." }),
      el("div", { class: "controls" }, [
        el("label", {}, ["Metric:", metricSel]),
        modeBtns, sideBtns, scaleBtns,
      ]),
    ]);

    const valsByBoundary = { book: {}, exchange: {} };
    const allNums = [];
    const byBNums = { book: [], exchange: [] };
    for (const boundary of ["book", "exchange"]) {
      for (const f of fVals) {
        for (const l of lVals) {
          if (l > f) continue;
          const k = `${f}:${l}`;
          if (state.sweepMode === "delta") {
            const cE = findSweepCell(boundary, "exact", state.sweepSide, f, l);
            const cR = findSweepCell(boundary, "residual", state.sweepSide, f, l);
            const mE = getCellMetricValue(cE, state.sweepMetric);
            const mR = getCellMetricValue(cR, state.sweepMetric);
            if (!cE || !cR || cE.missing || cR.missing) {
              valsByBoundary[boundary][k] = { val: null, status: "missing", reason: "exact or residual missing", cell: cR || cE };
            } else if (mE.status !== "ok" || mR.status !== "ok") {
              valsByBoundary[boundary][k] = { val: null, status: "suppressed", reason: mE.reason || mR.reason, cell: cR };
            } else {
              // Paired within-run median delta only!
              const shared = RUN_IDS.filter(r => cE.per_run[r] && cR.per_run[r]);
              const ds = [];
              for (const r of shared) {
                const ve = state.sweepMetric === "batch_mean_ns" ? (cE.per_run[r].batch_mean && cE.per_run[r].batch_mean.mean_ns_per_op) : cE.per_run[r].percentiles[state.sweepMetric];
                const vr = state.sweepMetric === "batch_mean_ns" ? (cR.per_run[r].batch_mean && cR.per_run[r].batch_mean.mean_ns_per_op) : cR.per_run[r].percentiles[state.sweepMetric];
                if (ve !== null && ve !== undefined && vr !== null && vr !== undefined) ds.push(vr - ve);
              }
              if (!ds.length) {
                valsByBoundary[boundary][k] = { val: null, status: "suppressed", reason: "no shared runs", cell: cR };
              } else {
                ds.sort((a, b) => a - b);
                const mid = ds.length % 2 ? ds[(ds.length - 1) / 2] : (ds[ds.length / 2 - 1] + ds[ds.length / 2]) / 2;
                valsByBoundary[boundary][k] = { val: mid, status: "ok", reason: "", cell: cR, exactCell: cE, perRunDeltas: ds };
                allNums.push(mid); byBNums[boundary].push(mid);
              }
            }
          } else {
            const c = findSweepCell(boundary, state.sweepMode, state.sweepSide, f, l);
            const m = getCellMetricValue(c, state.sweepMetric);
            valsByBoundary[boundary][k] = { ...m, cell: c };
            if (m.val !== null) { allNums.push(m.val); byBNums[boundary].push(m.val); }
          }
        }
      }
    }

    const diverging = state.sweepMode === "delta";
    const commonMin = allNums.length ? Math.min(...allNums) : 0;
    const commonMax = allNums.length ? Math.max(...allNums) : 1;

    const sweepGrid = el("div", { class: "sweep-grid" }, ["book", "exchange"].map(boundary => {
      const bNums = byBNums[boundary];
      const vmin = state.sweepScale === "common" ? commonMin : (bNums.length ? Math.min(...bNums) : 0);
      const vmax = state.sweepScale === "common" ? commonMax : (bNums.length ? Math.max(...bNums) : 1);
      const rows = [3, 2, 1, 0].map(ri => {
        const f = fVals[ri];
        return el("tr", {}, [
          el("th", { text: `F=${f}` }),
          ...lVals.map(l => {
            if (l > f) {
              return el("td", { class: "hm-cell impossible", "aria-label": `F=${f}, L=${l}: impossible`, text: "L > F" });
            }
            const k = `${f}:${l}`;
            const entry = valsByBoundary[boundary][k];
            const selected = state.selectedSweepKey === k;
            if (entry.status === "missing") {
              return el("td", { class: "hm-cell missing" + (selected ? " selected" : ""), tabindex: 0, text: "missing", onclick: () => { state.selectedSweepKey = k; renderSweep(); } });
            }
            if (entry.status === "suppressed") {
              return el("td", {
                class: "hm-cell suppressed" + (selected ? " selected" : ""), tabindex: 0,
                title: entry.reason,
                onclick: () => { state.selectedSweepKey = k; renderSweep(); },
                onkeydown: (e) => { if (e.key === "Enter" || e.key === " ") { e.preventDefault(); state.selectedSweepKey = k; renderSweep(); } },
              }, [el("span", { class: "hm-val", text: "supp" }), el("span", { class: "hm-sub", text: entry.reason.slice(0, 14) })]);
            }
            const { bg, fg } = heatColor(entry.val, vmin, vmax, diverging);
            const txt = diverging ? fmtSignedNs(entry.val).replace(" ns", "") : (entry.val >= 100 ? Math.round(entry.val) : entry.val.toFixed(1));
            const cellEl = el("td", {
              class: "hm-cell" + (selected ? " selected" : ""),
              style: `background:${bg};color:${fg}`,
              tabindex: 0, role: "button",
              "aria-label": `${boundary} F=${f} L=${l}: ${txt} ns`,
              onclick: () => { state.selectedSweepKey = k; renderSweep(); },
              onkeydown: (e) => { if (e.key === "Enter" || e.key === " ") { e.preventDefault(); state.selectedSweepKey = k; renderSweep(); } },
            }, [
              el("span", { class: "hm-val", text: txt }),
              el("span", { class: "hm-sub", text: "ns" }),
            ]);
            return cellEl;
          }),
        ]);
      });
      return el("div", {}, [
        el("h3", { text: boundary === "book" ? "OrderBook boundary" : "Exchange boundary" }),
        el("table", { class: "hm-table" }, [
          el("thead", {}, [el("tr", {}, [el("th", { text: "" }), ...lVals.map(l => el("th", { text: `L=${l}` }))])]),
          el("tbody", {}, rows),
        ]),
        el("div", { class: "legend-bar" + (diverging ? " div" : "") }),
        el("div", { class: "legend-labels" }, [
          el("span", { text: diverging ? `−${Math.max(Math.abs(vmin), Math.abs(vmax)).toFixed(0)} ns` : fmtNs(vmin) }),
          el("span", { text: diverging ? "0 ns" : (state.sweepScale === "common" ? "shared scale" : "boundary scale") }),
          el("span", { text: diverging ? `+${Math.max(Math.abs(vmin), Math.abs(vmax)).toFixed(0)} ns` : fmtNs(vmax) }),
        ]),
      ]);
    }));
    card.appendChild(sweepGrid);

    // Inline selected cell detail card.
    const [sf, sl] = state.selectedSweepKey.split(":").map(Number);
    const bkEntry = valsByBoundary.book[state.selectedSweepKey];
    const exEntry = valsByBoundary.exchange[state.selectedSweepKey];
    const focusCell = (exEntry && exEntry.cell) || (bkEntry && bkEntry.cell);
    const detail = el("div", { class: "card", style: "margin-top:14px;background:var(--band)" }, [
      el("h3", { text: `Selected workload: F=${sf}, L=${sl} (${state.sweepMode}, ${state.sweepSide}, metric=${state.sweepMetric})` }),
      el("div", { class: "kv-grid" }, [
        el("div", { class: "kv" }, [el("div", { class: "k", text: "OrderBook" }), el("div", { class: "v", text: bkEntry && bkEntry.val !== null ? (diverging ? fmtSignedNs(bkEntry.val) : fmtNs(bkEntry.val)) : (bkEntry ? `${bkEntry.status}: ${bkEntry.reason}` : "—") })]),
        el("div", { class: "kv" }, [el("div", { class: "k", text: "Exchange" }), el("div", { class: "v", text: exEntry && exEntry.val !== null ? (diverging ? fmtSignedNs(exEntry.val) : fmtNs(exEntry.val)) : (exEntry ? `${exEntry.status}: ${exEntry.reason}` : "—") })]),
        el("div", { class: "kv" }, [el("div", { class: "k", text: "Events (exact / res)" }), el("div", { class: "v", text: `F=${sf}, D=${sl} / ${sl + 1}, private=${2 * sf}, public=${sf + sl} / ${sf + sl + 1}` })]),
      ]),
      el("div", { class: "btn-group", style: "margin-top:10px" }, [
        bkEntry && bkEntry.cell ? el("button", { class: "btn primary", text: "Inspect Book Tail", onclick: () => { state.tailCellId = bkEntry.cell.cell_id; switchTab("tail", false); } }) : null,
        exEntry && exEntry.cell ? el("button", { class: "btn primary", text: "Inspect Exchange Tail", onclick: () => { state.tailCellId = exEntry.cell.cell_id; switchTab("tail", false); } }) : null,
        focusCell ? el("button", { class: "btn", text: "Inspect Reproduction", onclick: () => { state.reproCellId = focusCell.cell_id; switchTab("repro", false); } }) : null,
      ]),
    ]);
    card.appendChild(detail);
    root.appendChild(card);

    // Numeric comparison table alternative using selected metric's own [min, max].
    function fmtRange(entry, metric) {
      if (!entry || entry.status !== "ok") return "—";
      if (diverging && entry.perRunDeltas && entry.perRunDeltas.length) {
        return `[${fmtSignedNs(Math.min(...entry.perRunDeltas))}, ${fmtSignedNs(Math.max(...entry.perRunDeltas))}]`;
      }
      const ar = entry.cell && entry.cell.across_runs ? entry.cell.across_runs[metric] : null;
      if (!ar || ar.min === null || ar.max === null) return "—";
      return `[${fmtNs(ar.min)}, ${fmtNs(ar.max)}]`;
    }
    const tRows = [];
    for (const f of fVals) {
      for (const l of lVals) {
        if (l > f) continue;
        const k = `${f}:${l}`;
        const b = valsByBoundary.book[k];
        const x = valsByBoundary.exchange[k];
        tRows.push(el("tr", {}, [
          el("td", { class: "mono", text: `F=${f}, L=${l}` }),
          el("td", { class: "num", text: b && b.val !== null ? (diverging ? fmtSignedNs(b.val) : fmtNs(b.val)) : (b ? b.status : "—") }),
          el("td", { class: "num", text: fmtRange(b, state.sweepMetric) }),
          el("td", { class: "num", text: x && x.val !== null ? (diverging ? fmtSignedNs(x.val) : fmtNs(x.val)) : (x ? x.status : "—") }),
          el("td", { class: "num", text: fmtRange(x, state.sweepMetric) }),
        ]));
      }
    }
    root.appendChild(el("div", { class: "card" }, [
      el("h2", { text: "Sweep numeric table" }),
      el("div", { class: "table-wrap" }, [
        el("table", {}, [
          el("thead", {}, [el("tr", {}, [
            el("th", { text: "Grid (F, L)" }),
            el("th", { class: "num", text: `Book (${state.sweepMetric})` }),
            el("th", { class: "num", text: `Book ${state.sweepMetric} [min, max]` }),
            el("th", { class: "num", text: `Exchange (${state.sweepMetric})` }),
            el("th", { class: "num", text: `Exchange ${state.sweepMetric} [min, max]` }),
          ])]),
          el("tbody", {}, tRows),
        ]),
      ]),
    ]));
  }

  function renderTail() {
    const root = document.getElementById("panel-tail");
    root.textContent = "";

    const groups = ["all", ...Array.from(new Set(CELL_IDS.map(id => CELLS[id].group))).sort()];
    const matching = CELL_IDS.filter(id => {
      const c = CELLS[id];
      if (state.tailGroup !== "all" && c.group !== state.tailGroup) return false;
      if (state.tailSearch && !id.toLowerCase().includes(state.tailSearch.toLowerCase())) return false;
      return true;
    });
    if (matching.length && !matching.includes(state.tailCellId)) {
      state.tailCellId = matching[0];
    }
    const cell = CELLS[state.tailCellId];

    const quickIds = [
      "q2_sweep_grid__exchange__exact__buy__F=64_L=16",
      "q2_sweep_grid__book__exact__buy__F=64_L=16",
      "q4_routing__exchange__routing_partial_hit__buy__P=64_N=512_remote=65536",
      "q1_insert__exchange__insert_new_level__buy__P=256_N=512",
      "q1_match_state__book__match_last_order_removed__buy__P=256_N=512",
    ].filter(id => CELLS[id]);

    const groupSel = el("select", { "aria-label": "Filter group", onchange: (e) => { state.tailGroup = e.target.value; renderTail(); } },
      groups.map(g => el("option", { value: g, selected: state.tailGroup === g ? "selected" : null, text: g === "all" ? "All groups" : g }))
    );
    const searchInp = el("input", { type: "search", placeholder: "Search cell ID…", value: state.tailSearch, "aria-label": "Search cell ID", oninput: (e) => { state.tailSearch = e.target.value; renderTail(); } });
    const cellSel = el("select", { "aria-label": "Select cell", style: "max-width:100%", onchange: (e) => { state.tailCellId = e.target.value; renderTail(); } },
      matching.map(id => el("option", { value: id, selected: id === state.tailCellId ? "selected" : null, text: id }))
    );

    const ctrlCard = el("div", { class: "card" }, [
      el("h2", { text: "Tail Explorer · CCDF & Unsmoothed Time Order" }),
      el("div", { class: "chip-row" }, quickIds.map(id => el("button", { class: "btn" + (id === state.tailCellId ? " active" : ""), text: id.split("__").slice(1).join(" · "), onclick: () => { state.tailGroup = "all"; state.tailSearch = ""; state.tailCellId = id; renderTail(); } }))),
      el("div", { class: "controls" }, [
        el("label", {}, ["Group:", groupSel]),
        el("label", {}, ["Filter:", searchInp]),
        el("label", {}, ["Cell:", cellSel]),
      ]),
      el("div", { class: "legend-inline" }, RUN_IDS.map((rid, idx) =>
        el("label", { class: "run-toggle" }, [
          el("input", { type: "checkbox", checked: state.tailRuns.has(rid) ? "checked" : null, onchange: (e) => { if (e.target.checked) state.tailRuns.add(rid); else state.tailRuns.delete(rid); renderTail(); } }),
          el("span", { class: "swatch", style: `background:${RUN_COLORS[idx % RUN_COLORS.length]}` }),
          rid,
        ])
      )),
    ]);
    root.appendChild(ctrlCard);

    if (!cell || cell.missing) {
      root.appendChild(el("div", { class: "notice warn", text: "Selected cell has no recorded samples in this dataset." }));
      return;
    }

    const activeRuns = RUN_IDS.filter(rid => state.tailRuns.has(rid) && cell.per_run[rid]);
    const isBatched = cell.effective_mode === "batched_mean" || cell.effective_mode === "sustained";
    const firstRun = activeRuns.length ? cell.per_run[activeRuns[0]] : null;

    if (cell.resolution_limited) {
      root.appendChild(el("div", { class: "notice warn", text: `Resolution-limited: ${cell.resolution_reason}. Individual per-op percentiles are suppressed; displaying companion batched_mean.` }));
    } else if (firstRun && !isBatched) {
      const suppKeys = Object.entries(firstRun.percentiles.suppressed || {}).map(([k, r]) => `${k}: ${r}`);
      if (suppKeys.length) {
        root.appendChild(el("div", { class: "notice", text: `Suppressed unsupported tail percentiles — ${suppKeys.join(" · ")}` }));
      }
    } else if (isBatched) {
      root.appendChild(el("div", { class: "notice", text: `Mode is ${cell.effective_mode}: plotting per-op batch mean (elapsed_ns / batch_size). Individual per-op tails are suppressed.` }));
    }

    const chartsWrap = el("div", { class: "split-2" });

    // CCDF SVG (log10 Y-axis).
    const ccdfCard = el("div", { class: "card" }, [
      el("h3", { text: "Empirical CCDF (Exceedance probability vs latency, log₁₀ Y)" }),
      el("p", { class: "card-desc", text: "Exact unsmoothed P(X ≥ x) computed from integer counts. Steeper right tails reveal repeatable latency spikes across independent runs." }),
    ]);
    let xMin = Infinity, xMax = -Infinity, yFloor = 1.0;
    const ccdfSeries = activeRuns.map((rid, ri) => {
      const payload = cell.per_run[rid].ccdf;
      if (!payload || !payload.pts || !payload.pts.length) return null;
      const n = payload.n || 1;
      const bsize = payload.batch_size || 1;
      const pts = [];
      for (let i = 0; i < payload.pts.length; i += 2) {
        const x = payload.pts[i] / bsize;
        const p = payload.pts[i + 1] / n;
        if (x < xMin) xMin = x;
        if (x > xMax) xMax = x;
        if (p < yFloor) yFloor = p;
        pts.push([x, p, payload.pts[i + 1]]);
      }
      return { rid, ri: RUN_IDS.indexOf(rid), pts, n };
    }).filter(Boolean);

    if (ccdfSeries.length) {
      const W = 580, H = 310, ml = 56, mr = 18, mt = 18, mb = 44;
      const pw = W - ml - mr, ph = H - mt - mb;
      if (xMax <= xMin) xMax = xMin + 1;
      const logMin = Math.floor(Math.log10(Math.max(1e-5, yFloor)));
      const logMax = 0;
      const tx = x => ml + ((x - xMin) / (xMax - xMin)) * pw;
      const ty = p => mt + ((logMax - Math.log10(Math.max(Math.pow(10, logMin), p))) / (logMax - logMin)) * ph;

      const svg = svgEl("svg", { class: "chart medium", viewBox: `0 0 ${W} ${H}`, width: W, height: H, role: "img", "aria-label": "CCDF chart" });
      for (let exp = logMin; exp <= logMax; exp++) {
        const y = ty(Math.pow(10, exp));
        svg.appendChild(svgEl("line", { x1: ml, y1: y, x2: W - mr, y2: y, stroke: "#e2e8f0", "stroke-width": 1 }));
        svg.appendChild(svgEl("text", { x: ml - 6, y: y + 4, "text-anchor": "end", "font-family": "ui-monospace, monospace", "font-size": 10, fill: "#495f74", text: exp === 0 ? "1" : `1e${exp}` }));
      }
      for (let i = 0; i <= 4; i++) {
        const xv = xMin + (i / 4) * (xMax - xMin);
        const x = tx(xv);
        svg.appendChild(svgEl("line", { x1: x, y1: mt, x2: x, y2: H - mb, stroke: "#edf2f7", "stroke-width": 1 }));
        svg.appendChild(svgEl("text", { x, y: H - mb + 15, "text-anchor": "middle", "font-family": "ui-monospace, monospace", "font-size": 10, fill: "#495f74", text: xv >= 100 ? Math.round(xv) : xv.toFixed(1) }));
      }
      svg.appendChild(svgEl("text", { x: ml + pw / 2, y: H - 6, "text-anchor": "middle", "font-size": 11, fill: "#495f74", text: isBatched ? "Latency per op (ns, batch mean)" : "Latency (ns)" }));

      // Vertical markers for supported median percentiles + raw_max.
      if (!isBatched) {
        [["p50", "#006e66"], ["p95", "#3455a3"], ["p99", "#b45309"], ["p99_9", "#991b1b"], ["raw_max", "#14253a"]].forEach(([pk, col]) => {
          const mv = cell.across_runs[pk] && cell.across_runs[pk].median;
          if (mv === null || mv === undefined || mv < xMin || mv > xMax) return;
          const mx = tx(mv);
          svg.appendChild(svgEl("line", { x1: mx, y1: mt, x2: mx, y2: H - mb, stroke: col, "stroke-dasharray": "3,3", "stroke-width": 1.1 }));
          svg.appendChild(svgEl("text", { x: mx, y: mt + 10, "text-anchor": "end", "font-family": "ui-monospace, monospace", "font-size": 9, fill: col, text: pk === "p99_9" ? "p99.9" : (pk === "raw_max" ? "max" : pk) }));
        });
      }

      ccdfSeries.forEach(s => {
        let d = "";
        s.pts.forEach((pt, idx) => {
          const px = tx(pt[0]), py = ty(pt[1]);
          if (idx === 0) d += `M${px.toFixed(1)},${py.toFixed(1)}`;
          else d += `H${px.toFixed(1)}V${py.toFixed(1)}`;
        });
        svg.appendChild(svgEl("path", { d, fill: "none", stroke: RUN_COLORS[s.ri % RUN_COLORS.length], "stroke-width": 2, "stroke-dasharray": RUN_DASHES[s.ri % RUN_DASHES.length] }));
        const last = s.pts[s.pts.length - 1];
        const dot = runShape(tx(last[0]), ty(last[1]), s.ri, RUN_COLORS[s.ri % RUN_COLORS.length], `${s.rid} max`);
        dot.addEventListener("mousemove", (evt) => showTip(evt, [`${s.rid} raw max`, `${fmtNs(last[0])}`, `P(X>=x)=${last[1].toExponential(2)} (${last[2]}/${s.n})`]));
        dot.addEventListener("mouseleave", hideTip);
        svg.appendChild(dot);
      });
      ccdfCard.appendChild(el("div", { class: "svg-wrap" }, [svg]));
    } else {
      ccdfCard.appendChild(el("div", { class: "notice", text: "No CCDF data available for selected runs." }));
    }
    chartsWrap.appendChild(ccdfCard);

    // Unsmoothed Time-Order Scatter SVG.
    const toCard = el("div", { class: "card" }, [
      el("h3", { text: "Unsmoothed Time-Order Scatter (sample_idx vs latency)" }),
      el("p", { class: "card-desc", text: "Raw unsmoothed observations at exact original sample indices (fixed stride + upper outliers including raw max) to expose thermal drift and spikes." }),
    ]);
    let idxMax = 1, tMin = Infinity, tMax = -Infinity;
    const toSeries = activeRuns.map(rid => {
      const payload = cell.per_run[rid].time_order;
      if (!payload || !payload.pts || !payload.pts.length) return null;
      const bsize = payload.batch_size || 1;
      const pts = [];
      for (let i = 0; i < payload.pts.length; i += 2) {
        const sidx = payload.pts[i];
        const val = payload.pts[i + 1] / bsize;
        if (sidx > idxMax) idxMax = sidx;
        if (val < tMin) tMin = val;
        if (val > tMax) tMax = val;
        pts.push([sidx, val]);
      }
      return { rid, ri: RUN_IDS.indexOf(rid), pts };
    }).filter(Boolean);

    if (toSeries.length) {
      const W = 580, H = 310, ml = 56, mr = 18, mt = 18, mb = 44;
      const pw = W - ml - mr, ph = H - mt - mb;
      if (tMax <= tMin) tMax = tMin + 1;
      const tx = i => ml + (i / idxMax) * pw;
      const ty = v => mt + ((tMax - v) / (tMax - tMin)) * ph;
      const svg = svgEl("svg", { class: "chart medium", viewBox: `0 0 ${W} ${H}`, width: W, height: H, role: "img", "aria-label": "Unsmoothed time order scatter" });
      for (let i = 0; i <= 4; i++) {
        const v = tMin + (i / 4) * (tMax - tMin);
        const y = ty(v);
        svg.appendChild(svgEl("line", { x1: ml, y1: y, x2: W - mr, y2: y, stroke: "#e2e8f0", "stroke-width": 1 }));
        svg.appendChild(svgEl("text", { x: ml - 6, y: y + 4, "text-anchor": "end", "font-family": "ui-monospace, monospace", "font-size": 10, fill: "#495f74", text: v >= 100 ? Math.round(v) : v.toFixed(1) }));
      }
      svg.appendChild(svgEl("text", { x: ml, y: H - mb + 15, "font-family": "ui-monospace, monospace", "font-size": 10, fill: "#495f74", text: "0" }));
      svg.appendChild(svgEl("text", { x: W - mr, y: H - mb + 15, "text-anchor": "end", "font-family": "ui-monospace, monospace", "font-size": 10, fill: "#495f74", text: String(idxMax) }));
      svg.appendChild(svgEl("text", { x: ml + pw / 2, y: H - 6, "text-anchor": "middle", "font-size": 11, fill: "#495f74", text: "Sample index (unsmoothed order)" }));

      toSeries.forEach(s => {
        const col = RUN_COLORS[s.ri % RUN_COLORS.length];
        s.pts.forEach(([sidx, val]) => {
          const cx = tx(sidx), cy = ty(val);
          const dot = svgEl("circle", { cx, cy, r: 2.8, fill: col, "fill-opacity": 0.78 });
          dot.addEventListener("mousemove", (evt) => showTip(evt, [s.rid, `sample_idx: ${sidx}`, `latency: ${fmtNs(val)}`]));
          dot.addEventListener("mouseleave", hideTip);
          svg.appendChild(dot);
        });
      });
      toCard.appendChild(el("div", { class: "svg-wrap" }, [svg]));
    } else {
      toCard.appendChild(el("div", { class: "notice", text: "No time-order scatter points available." }));
    }
    chartsWrap.appendChild(toCard);
    root.appendChild(chartsWrap);

    // Per-run stats + canary drift table.
    const diagByRun = {};
    (DATA.run_diagnostics || []).forEach(d => { diagByRun[d.run_id] = d; });
    root.appendChild(el("div", { class: "card" }, [
      el("h3", { text: "Per-run percentiles, warm-up stability & canary drift" }),
      el("div", { class: "table-wrap" }, [
        el("table", {}, [
          el("thead", {}, [el("tr", {}, [
            el("th", { text: "Run ID" }),
            el("th", { class: "num", text: "n" }),
            el("th", { class: "num", text: "p50" }),
            el("th", { class: "num", text: "p95" }),
            el("th", { class: "num", text: "p99" }),
            el("th", { class: "num", text: "p99.9" }),
            el("th", { class: "num", text: "Raw max" }),
            el("th", { class: "num", text: "Zero-tick %" }),
            el("th", { class: "num", text: "Warmup 1→2" }),
            el("th", { class: "num", text: "Canary drift" }),
            el("th", { text: "Loadavg" }),
          ])]),
          el("tbody", {}, activeRuns.map(rid => {
            const r = cell.per_run[rid];
            const p = r.percentiles;
            const d = diagByRun[rid] || {};
            return el("tr", {}, [
              el("td", { class: "mono", text: rid }),
              el("td", { class: "num", text: String(p.n || (r.batch_mean ? r.batch_mean.batch_count : 0)) }),
              el("td", { class: "num", text: p.p50 !== null ? fmtNs(p.p50) : "supp" }),
              el("td", { class: "num", text: p.p95 !== null ? fmtNs(p.p95) : "supp" }),
              el("td", { class: "num", text: p.p99 !== null ? fmtNs(p.p99) : "supp" }),
              el("td", { class: "num", text: p.p99_9 !== null ? fmtNs(p.p99_9) : "supp" }),
              el("td", { class: "num", text: p.raw_max !== null ? fmtNs(p.raw_max) : (r.batch_mean ? fmtNs(r.batch_mean.max_ns_per_op) : "—") }),
              el("td", { class: "num", text: `${(r.zero_tick_fraction * 100).toFixed(2)}%` }),
              el("td", { class: "num", text: r.warmup_first_half_median_ns != null && r.warmup_second_half_median_ns != null ? `${Math.round(r.warmup_first_half_median_ns)}→${Math.round(r.warmup_second_half_median_ns)}` : "—" }),
              el("td", { class: "num", text: d.canary_drift_pct !== null && d.canary_drift_pct !== undefined ? `${Number(d.canary_drift_pct).toFixed(1)}%` : "—" }),
              el("td", { class: "mono", text: `${d.loadavg_before ?? "?"} → ${d.loadavg_after ?? "?"}` }),
            ]);
          })),
        ]),
      ]),
    ]));
  }

  function renderMemory() {
    const root = document.getElementById("panel-memory");
    root.textContent = "";
    const as = DATA.allocations_summary || {};
    root.appendChild(el("div", { class: "notice" }, [
      el("strong", { text: "Separate instrumented process: " }),
      "Allocation counters were collected by ", el("code", { text: "gojupa_b1_alloc" }),
      " using identical traces, completely separate from timed runs so timing carries zero hook overhead. ",
      as.coverage_statement || "",
    ]));

    // 4 self-controls table.
    root.appendChild(el("div", { class: "card" }, [
      el("h2", { text: "Allocation instrumentation self-controls" }),
      el("div", { class: "table-wrap" }, [
        el("table", {}, [
          el("thead", {}, [el("tr", {}, [
            el("th", { text: "Control" }),
            el("th", { text: "Status" }),
            el("th", { class: "num", text: "Allocs" }),
            el("th", { class: "num", text: "Req bytes" }),
            el("th", { class: "num", text: "Frees" }),
            el("th", { class: "num", text: "Array allocs" }),
            el("th", { class: "num", text: "Aligned allocs" }),
          ])]),
          el("tbody", {}, (as.controls || []).map(c => el("tr", {}, [
            el("td", { class: "mono", text: c.name }),
            el("td", {}, [el("span", { class: c.passed ? "pill pass" : "pill fail", text: c.passed ? "PASS" : "FAIL" })]),
            el("td", { class: "num", text: String(c.alloc_calls) }),
            el("td", { class: "num", text: String(c.requested_bytes) }),
            el("td", { class: "num", text: String(c.free_calls) }),
            el("td", { class: "num", text: String(c.array_alloc_calls ?? 0) }),
            el("td", { class: "num", text: String(c.aligned_alloc_calls ?? 0) }),
          ]))),
        ]),
      ]),
    ]));

    // Grouped bar chart for representative allocation contrasts.
    const chartPick = [
      ["insert existing (P=64)", "q1_insert__book__insert_existing_level__buy__P=64_N=512"],
      ["insert new (P=64)", "q1_insert__book__insert_new_level__buy__P=64_N=512"],
      ["match partial (P=64)", "q1_match_state__ladder__match_partial__buy__P=64_N=512"],
      ["match successor (P=64)", "q1_match_state__ladder__match_full_with_successor__buy__P=64_N=512"],
      ["match last (P=64)", "q1_match_state__ladder__match_last_order_removed__buy__P=64_N=512"],
      ["prior H=0 (cap=64)", "q3_buffers__book__prior_h0__buy__F=1_L=1_P=64_N=512"],
      ["prior H=64 (cap=64)", "q3_buffers__book__prior_h64__buy__F=1_L=1_P=64_N=512"],
      ["warmed (F=64,L=16)", "q3_buffers__book__warmed__buy__F=64_L=16_P=128_N=1024"],
      ["growing (F=64,L=16)", "q3_buffers__book__growing__buy__F=64_L=16_P=128_N=1024"],
      ["snapshot create (N=512)", "q5_observation__observation__book_snapshot_create__buy__P=64_N=512"],
      ["recorder_clear (F=64)", "q5_observation__observation__recorder_clear__both__F=64_L=16"],
    ].map(([lbl, id]) => {
      const c = CELLS[id];
      return c && c.alloc ? { lbl, a: c.alloc } : null;
    }).filter(Boolean);

    if (chartPick.length) {
      const W = 900, rowH = 28, ml = 200, mr = 140, mt = 24, mb = 28;
      const pw = W - ml - mr;
      const maxC = Math.max(1, ...chartPick.flatMap(d => [d.a.alloc_calls_per_op || 0, d.a.free_calls_per_op || 0]));
      const H = mt + chartPick.length * rowH + mb;
      const svg = svgEl("svg", { class: "chart wide", viewBox: `0 0 ${W} ${H}`, width: W, height: H, role: "img", "aria-label": "Allocations and frees per operation" });
      chartPick.forEach((d, i) => {
        const y = mt + i * rowH;
        const aw = ((d.a.alloc_calls_per_op || 0) / maxC) * pw;
        const fw = ((d.a.free_calls_per_op || 0) / maxC) * pw;
        if (i % 2 === 1) svg.appendChild(svgEl("rect", { x: 0, y, width: W, height: rowH, fill: "#f1f5f8" }));
        svg.appendChild(svgEl("text", { x: 8, y: y + 18, "font-size": 11, fill: "#14253a", text: d.lbl }));
        svg.appendChild(svgEl("rect", { x: ml, y: y + 5, width: Math.max(0, aw), height: 8, rx: 2, fill: "#b42318" }));
        svg.appendChild(svgEl("rect", { x: ml, y: y + 15, width: Math.max(0, fw), height: 8, rx: 2, fill: "#3455a3" }));
        svg.appendChild(svgEl("text", { x: W - 8, y: y + 17, "text-anchor": "end", "font-family": "ui-monospace, monospace", "font-size": 10.5, fill: "#495f74", text: `A:${(d.a.alloc_calls_per_op || 0).toFixed(1)} F:${(d.a.free_calls_per_op || 0).toFixed(1)} (${Math.round(d.a.requested_bytes_per_op || 0)}B)` }));
      });
      root.appendChild(el("div", { class: "card" }, [
        el("h2", { text: "Representative allocations vs frees per operation" }),
        el("div", { class: "legend-inline" }, [
          el("span", { class: "run-toggle" }, [el("span", { class: "swatch", style: "background:#b42318" }), "alloc calls/op"]),
          el("span", { class: "run-toggle" }, [el("span", { class: "swatch", style: "background:#3455a3" }), "free calls/op"]),
        ]),
        el("div", { class: "svg-wrap" }, [svg]),
      ]));
    }

    // D080 43-cell matrix (both single_op and d080_steady_trace).
    const d080 = as.d080_matrix || [];
    root.appendChild(el("div", { class: "card" }, [
      el("h2", { text: `D080 Compliance Matrix (${d080.filter(r => r.passed).length}/${d080.length} passed)` }),
      el("p", { class: "card-desc", text: "All ladder reads (19) and ladder front matches (24) must perform 0 new allocations in both isolated single_op and multi-op d080_steady_trace runs. Frees on exhausted orders/levels are permitted and reported separately." }),
      el("div", { class: "table-wrap" }, [
        el("table", {}, [
          el("thead", {}, [el("tr", {}, [
            el("th", { text: "Cell ID" }),
            el("th", { text: "D080" }),
            el("th", { class: "num", text: "Allocs/op (single / steady)" }),
            el("th", { class: "num", text: "Bytes/op (single / steady)" }),
            el("th", { class: "num", text: "Frees/op (single / steady)" }),
          ])]),
          el("tbody", {}, d080.map(r => {
            const st = r.steady_trace;
            return el("tr", { class: r.passed ? "" : "highlight" }, [
              el("td", { class: "mono", text: r.cell_id }),
              el("td", {}, [el("span", { class: r.passed ? "pill pass" : "pill fail", text: r.status.toUpperCase() })]),
              el("td", { class: "num", text: `${r.alloc_calls_per_op === null ? "missing" : r.alloc_calls_per_op} / ${st ? st.alloc_calls_per_op : "—"}` }),
              el("td", { class: "num", text: `${r.requested_bytes_per_op === null ? "missing" : r.requested_bytes_per_op} / ${st ? st.requested_bytes_per_op : "—"}` }),
              el("td", { class: "num", text: `${r.free_calls_per_op === null ? "missing" : r.free_calls_per_op} / ${st ? st.free_calls_per_op : "—"}` }),
            ]);
          })),
        ]),
      ]),
    ]));

    // Full sortable allocations table.
    const allocRows = CELL_IDS.filter(id => CELLS[id].alloc).map(id => ({ id, a: CELLS[id].alloc }));
    allocRows.sort((x, y) => {
      const { col, dir } = state.allocSort;
      if (col === "alloc") return ((x.a.alloc_calls_per_op || 0) - (y.a.alloc_calls_per_op || 0)) * dir;
      if (col === "bytes") return ((x.a.requested_bytes_per_op || 0) - (y.a.requested_bytes_per_op || 0)) * dir;
      if (col === "frees") return ((x.a.free_calls_per_op || 0) - (y.a.free_calls_per_op || 0)) * dir;
      return x.id.localeCompare(y.id) * dir;
    });
    const aHdr = (lbl, col, cls) => el("th", { class: cls || "" }, [
      el("button", { class: "sort-btn", text: lbl, onclick: () => { state.allocSort = { col, dir: state.allocSort.col === col ? -state.allocSort.dir : -1 }; renderMemory(); } }),
    ]);
    root.appendChild(el("div", { class: "card" }, [
      el("h2", { text: "All instrumented cells (private capacities marked unknown)" }),
      el("div", { class: "table-wrap" }, [
        el("table", {}, [
          el("thead", {}, [el("tr", {}, [
            aHdr("Cell ID", "id"),
            aHdr("Allocs/op", "alloc", "num"),
            aHdr("Bytes/op", "bytes", "num"),
            aHdr("Frees/op", "frees", "num"),
            el("th", { text: "Obs cap before→after" }),
            el("th", { text: "Private capacity" }),
          ])]),
          el("tbody", {}, allocRows.map(({ id, a }) => el("tr", {}, [
            el("td", { class: "mono", text: id }),
            el("td", { class: "num", text: String(a.alloc_calls_per_op ?? 0) }),
            el("td", { class: "num", text: String(a.requested_bytes_per_op ?? 0) }),
            el("td", { class: "num", text: String(a.free_calls_per_op ?? 0) }),
            el("td", { class: "mono", text: `${a.observable_capacity_before ?? "unknown"} → ${a.observable_capacity_after ?? "unknown"}` }),
            el("td", { class: "mono", text: a.private_capacity_status ?? "unknown" }),
          ]))),
        ]),
      ]),
    ]));
  }

  function filteredReproIds() {
    return CELL_IDS.filter(id => {
      const c = CELLS[id];
      if (state.reproGroup !== "all" && c.group !== state.reproGroup) return false;
      if (state.reproBoundary !== "all" && c.boundary !== state.reproBoundary) return false;
      if (state.reproSearch && !id.toLowerCase().includes(state.reproSearch.toLowerCase())) return false;
      return true;
    });
  }

  function exportFilteredCsv() {
    const ids = filteredReproIds();
    const header = ["cell_id", "group", "boundary", "variant", "side", "effective_mode", "resolution_limited", "p50_median_ns", "p50_min_ns", "p50_max_ns", "p95_median_ns", "p99_median_ns", "p99_9_median_ns", "raw_max_median_ns", "batch_mean_median_ns", "alloc_calls_per_op", "free_calls_per_op", "fixture_digest", "work_digest"];
    const lines = [header.join(",")];
    const escCsv = v => {
      const s = v === null || v === undefined ? "" : String(v);
      return (s.includes(",") || s.includes('"') || s.includes("\n")) ? '"' + s.replaceAll('"', '""') + '"' : s;
    };
    ids.forEach(id => {
      const c = CELLS[id];
      const ar = c.across_runs;
      lines.push([
        id, c.group, c.boundary, c.variant, c.side, c.effective_mode, c.resolution_limited,
        ar.p50.median, ar.p50.min, ar.p50.max, ar.p95.median, ar.p99.median, ar.p99_9.median,
        ar.raw_max.median, ar.batch_mean_ns.median,
        c.alloc ? c.alloc.alloc_calls_per_op : "", c.alloc ? c.alloc.free_calls_per_op : "",
        c.validation.fixture_digest, c.validation.work_digest,
      ].map(escCsv).join(","));
    });
    const blob = new Blob([lines.join("\n") + "\n"], { type: "text/csv;charset=utf-8" });
    const url = URL.createObjectURL(blob);
    const a = document.createElement("a");
    a.href = url;
    a.download = `${DATA.artifact_id || "gojupa-b1"}-filtered-${ids.length}.csv`;
    document.body.appendChild(a);
    a.click();
    document.body.removeChild(a);
    setTimeout(() => URL.revokeObjectURL(url), 1000);
  }

  function renderRepro() {
    const root = document.getElementById("panel-repro");
    root.textContent = "";

    const groups = ["all", ...Array.from(new Set(CELL_IDS.map(id => CELLS[id].group))).sort()];
    const boundaries = ["all", ...Array.from(new Set(CELL_IDS.map(id => CELLS[id].boundary))).sort()];
    const filteredIds = filteredReproIds();
    if (filteredIds.length && !filteredIds.includes(state.reproCellId)) {
      state.reproCellId = filteredIds[0];
    }

    const rGroupSel = el("select", { "aria-label": "Filter reproduction group", onchange: (e) => { state.reproGroup = e.target.value; renderRepro(); } },
      groups.map(g => el("option", { value: g, selected: state.reproGroup === g ? "selected" : null, text: g === "all" ? "All groups" : g }))
    );
    const rBoundSel = el("select", { "aria-label": "Filter reproduction boundary", onchange: (e) => { state.reproBoundary = e.target.value; renderRepro(); } },
      boundaries.map(b => el("option", { value: b, selected: state.reproBoundary === b ? "selected" : null, text: b === "all" ? "All boundaries" : b }))
    );
    const rSearchInp = el("input", { type: "search", placeholder: "Search cell ID…", value: state.reproSearch, "aria-label": "Filter reproduction cell ID", oninput: (e) => { state.reproSearch = e.target.value; renderRepro(); } });
    const cellSel = el("select", { "aria-label": "Select cell for reproduction", style: "max-width:100%", onchange: (e) => { state.reproCellId = e.target.value; renderRepro(); } },
      filteredIds.map(id => el("option", { value: id, selected: id === state.reproCellId ? "selected" : null, text: id }))
    );
    const cell = CELLS[state.reproCellId] || (filteredIds.length ? CELLS[filteredIds[0]] : null);
    const firstRun = cell ? cell.per_run[RUN_IDS.find(r => cell.per_run[r])] : null;
    const regenCmd = `python3 -m benchmarks.report.cli <run_dir> --out-dir <out_dir>`;
    const runCellCmd = cell ? `python3 benchmarks/run_b1.py run-timed --run-id repro-r1 --run-index 1 --seed ${DATA.manifest.seed} --out-dir artifacts/repro` : "";

    const copyReproBtn = el("button", { class: "btn", text: "Copy commands", onclick: () => copyText(runCellCmd + "\n" + regenCmd, copyReproBtn) });
    const csvBtn = el("button", { class: "btn primary", text: `Export Filtered CSV (${filteredIds.length} cells)`, onclick: exportFilteredCsv });

    const insp = el("div", { class: "card" }, [
      el("h2", { text: "Reproduction inspector" }),
      el("div", { class: "controls" }, [
        el("label", {}, ["Group:", rGroupSel]),
        el("label", {}, ["Boundary:", rBoundSel]),
        el("label", {}, ["Filter:", rSearchInp]),
      ]),
      el("div", { class: "controls" }, [el("label", {}, ["Cell:", cellSel]), copyReproBtn, csvBtn]),
    ]);
    if (cell) {
      insp.appendChild(el("div", { class: "kv-grid" }, [
        ["group / boundary", `${cell.group} / ${cell.boundary}`],
        ["variant / side", `${cell.variant} / ${cell.side}`],
        ["params", cell.params_raw],
        ["fixture_digest", cell.validation.fixture_digest],
        ["work_digest", cell.validation.work_digest],
        ["snapshot_digest", cell.validation.snapshot_digest],
        ["id_history", JSON.stringify((firstRun && firstRun.id_history) || cell.validation.id_history || {})],
        ["obs cap before→after", firstRun ? `${firstRun.observable_capacity_before ?? "unknown"} → ${firstRun.observable_capacity_after ?? "unknown"}` : "unknown"],
        ["private capacity", firstRun ? (firstRun.private_capacity_status ?? "unknown") : "unknown"],
        ["peak batch bytes", firstRun ? String(firstRun.estimated_peak_batch_bytes ?? 0) : "0"],
        ["raw CSV key", `run_id=<id>, cell_id=${cell.cell_id}`],
        ["batch cache note", "Multi-instance fixture batches touch more cache lines than a single hot instance."],
      ].map(([k, v]) => el("div", { class: "kv" }, [el("div", { class: "k", text: k }), el("div", { class: "v", text: v })]))));
      insp.appendChild(el("pre", { class: "cmd", text: `${runCellCmd}\n${regenCmd}` }));
    }
    root.appendChild(insp);

    // Host environment & exclusions.
    const host = DATA.manifest.host_env || {};
    const hostRows = Object.entries(host).map(([k, v]) => el("tr", {}, [el("td", { class: "mono", text: k }), el("td", { class: "mono", text: typeof v === "object" ? JSON.stringify(v) : String(v) })]));
    const excl = DATA.manifest.exclusions || [];
    root.appendChild(el("div", { class: "split-2" }, [
      el("div", { class: "card" }, [
        el("h3", { text: "Host environment & build metadata" }),
        el("div", { class: "table-wrap" }, [el("table", {}, [el("tbody", {}, hostRows)])]),
      ]),
      el("div", { class: "card" }, [
        el("h3", { text: "Measurement exclusions & disclosures" }),
        el("ul", {}, excl.map(item => el("li", { text: item }))),
        el("p", { class: "card-desc", text: `Production baseline commit: ${DATA.manifest.production_baseline_commit} (matches src/&tests/: ${DATA.manifest.production_tree_matches}). Harness commit: ${DATA.manifest.harness_commit || "unknown"}. src/*.hpp SHA-256: ${DATA.manifest.src_sha256 || "unknown"}.` }),
      ]),
    ]));

    // Empirical B1.3 cost estimate + resumable commands.
    const ce = DATA.b13_cost_estimate || {};
    const cmdsText = (ce.resumable_commands || []).join("\n");
    const copyB13Btn = el("button", { class: "btn", text: "Copy B1.3 commands", onclick: () => copyText(cmdsText, copyB13Btn) });
    const primTotal = Number(ce.b13_primary_only_total_samples || 0);
    const compTotal = Math.max(0, Number(ce.b13_total_samples || 0) - primTotal);
    root.appendChild(el("div", { class: "card" }, [
      el("h2", { text: "Empirical B1.3 full-campaign cost estimate" }),
      el("p", {
        class: "card-desc",
        text: `Planned buckets: ${ce.b13_sweep_cells ?? "?"} sweep (100k), ${ce.b13_other_single_cells ?? "?"} other single_op (10k), ${ce.b13_batched_cells ?? "?"} native batched (500), ${ce.b13_sustained_cells ?? 1} sustained (5×1s). On this host, ${ce.b13_companion_cells ?? 0} single_op cells also run companion batches (500/run).`,
      }),
      el("div", { class: "kv-grid", style: "margin-bottom:10px" }, [
        ["Est. total (this host)", `${ce.estimated_total_minutes ?? "?"} min (${ce.estimated_run_minutes ?? "?"} min/run)`],
        ["Est. total (1 ns host, no companion)", `${ce.estimated_primary_only_total_minutes ?? "?"} min (${ce.estimated_primary_only_run_minutes ?? "?"} min/run)`],
        ["Total raw CSV rows (5 runs)", `${Number(ce.b13_total_samples || 0).toLocaleString()} (${primTotal.toLocaleString()} prim + ${compTotal.toLocaleString()} comp)`],
        ["Est. raw CSV size", `${ce.estimated_raw_csv_mb ?? "?"} MiB (primary only: ${ce.estimated_primary_only_raw_csv_mb ?? "?"} MiB)`],
        ["Phase breakdown / run", `primary ${ce.estimated_primary_sec_per_run ?? "?"}s · companion ${ce.estimated_companion_sec_per_run ?? "?"}s · warmup ${ce.estimated_warmup_sec_per_run ?? "?"}s · fixed ${ce.estimated_run_overhead_sec ?? "?"}s`],
        ["Bytes/CSV row", `${ce.empirical_bytes_per_csv_row ?? "?"} B`],
      ].map(([k, v]) => el("div", { class: "kv" }, [el("div", { class: "k", text: k }), el("div", { class: "v", text: v })]))),
      copyB13Btn,
      el("pre", { class: "cmd", text: cmdsText }),
    ]));
  }

  renderOverview();
})();
"""


def render_html_report(summary: dict[str, Any]) -> str:
    """Render deterministic, 100% offline self-contained interactive report.html."""
    manifest = summary.get("manifest", {})
    host = manifest.get("host_env", {})
    run_kind = str(manifest.get("run_kind", "pilot"))
    completeness = str(manifest.get("completeness", "partial"))
    is_pilot = run_kind != "full"
    failed_runs = manifest.get("failed_runs", [])
    alloc_sum = summary.get("allocations_summary", {})
    d080_ok = bool(alloc_sum.get("d080_passed")) and bool(alloc_sum.get("controls_passed"))
    prod_match = bool(manifest.get("production_tree_matches", False))
    commit_short = str(manifest.get("production_baseline_commit", "unknown"))[:7]
    stats_c = summary.get("stats_contract", {})

    esc = lambda x: html.escape(str(x), quote=True)
    banner_cls = "pilot-banner" if is_pilot else "pilot-banner full"
    banner_msg = (
        "PILOT ONLY — NOT THE B1.3 BASELINE · Validates harness, oracle checks, and visualization pipeline only."
        if is_pilot
        else "B1.3 FULL BASELINE CAMPAIGN"
    )
    partial_html = ""
    if completeness != "complete" or failed_runs:
        partial_html = (
            f'<div class="partial-banner" role="alert">'
            f'INCOMPLETE / PARTIAL DATASET · completeness={esc(completeness)} · '
            f'failed_runs={len(failed_runs)} · missing cells are explicitly marked dashed.'
            f"</div>"
        )

    embedded_json = _safe_json_for_script(summary)
    run_ids = ", ".join(manifest.get("timed_run_ids", []))
    cpu = host.get("cpu_brand") or host.get("machine") or "unknown"
    compiler = host.get("compiler") or "unknown"
    flags = host.get("cxx_flags") or host.get("build_type") or "Release"

    return f"""<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Gojupa B1 Benchmark Report ({esc(run_kind.upper())})</title>
<style>{_CSS}</style>
</head>
<body>
<div class="{banner_cls}" role="region" aria-label="Benchmark status banner">
  <span>{esc(banner_msg)}</span>
  <span>artifact: {esc(manifest.get("artifact_id", "gojupa-b1"))}</span>
</div>
{partial_html}
<main class="container">
  <header class="top">
    <div>
      <div class="brand-row">
        <span class="bars" aria-hidden="true"><span></span><span></span><span></span></span>
        <span>GOJUPA / SLICE 1 · B1 BENCHMARK</span>
      </div>
      <h1>What makes an order expensive?</h1>
      <div class="subtitle">Offline, deterministic, raw-sample benchmark report · schema <code>{esc(summary.get("schema_version", ""))}</code></div>
    </div>
    <div class="badges">
      <span class="pill {'pass' if d080_ok else 'fail'}">{'D080 PASS' if d080_ok else 'D080 FAIL'}</span>
      <span class="pill {'pass' if prod_match else 'warn'}">prod {esc(commit_short)} {'MATCH' if prod_match else 'DIFF'}</span>
      <span class="pill {'info' if is_pilot else 'pass'}">{esc(run_kind.upper())}</span>
    </div>
  </header>

  <section class="meta-strip" aria-label="Run environment metadata">
    <span><strong>Host:</strong> {esc(cpu)}</span>
    <span><strong>Compiler:</strong> {esc(compiler)}</span>
    <span><strong>Flags:</strong> {esc(flags)}</span>
    <span><strong>Clock res:</strong> {esc(stats_c.get("max_clock_resolution_ns", "?"))} ns</span>
    <span><strong>Seed:</strong> {esc(manifest.get("seed", 42))}</span>
    <span><strong>Runs:</strong> {esc(run_ids)}</span>
  </section>

  <nav class="tabs" role="tablist" aria-label="Report views">
    <button role="tab" id="tab-overview" data-tab="overview" aria-controls="panel-overview" aria-selected="true" tabindex="0">Overview</button>
    <button role="tab" id="tab-sweep" data-tab="sweep" aria-controls="panel-sweep" aria-selected="false" tabindex="-1">Sweep Explorer</button>
    <button role="tab" id="tab-tail" data-tab="tail" aria-controls="panel-tail" aria-selected="false" tabindex="-1">Tail Explorer</button>
    <button role="tab" id="tab-memory" data-tab="memory" aria-controls="panel-memory" aria-selected="false" tabindex="-1">Memory</button>
    <button role="tab" id="tab-repro" data-tab="repro" aria-controls="panel-repro" aria-selected="false" tabindex="-1">Reproduction</button>
  </nav>

  <section id="panel-overview" class="panel active" role="tabpanel" aria-labelledby="tab-overview"></section>
  <section id="panel-sweep" class="panel" role="tabpanel" aria-labelledby="tab-sweep"></section>
  <section id="panel-tail" class="panel" role="tabpanel" aria-labelledby="tab-tail"></section>
  <section id="panel-memory" class="panel" role="tabpanel" aria-labelledby="tab-memory"></section>
  <section id="panel-repro" class="panel" role="tabpanel" aria-labelledby="tab-repro"></section>

  <footer class="foot">
    <span>100% offline self-contained HTML · zero external scripts, fonts, or CDNs</span>
    <span>Nearest-rank percentiles require n·(1−p) ≥ 100 · never pooled across runs · raw outliers retained</span>
  </footer>
</main>
<div id="tooltip" class="tooltip" role="tooltip"></div>
<script id="b1-report-data" type="application/json">{embedded_json}</script>
<script>{_JS}</script>
</body>
</html>
"""
