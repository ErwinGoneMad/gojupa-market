#!/usr/bin/env python3
"""Independent fidelity verifier for Gojupa B1 summary.json, overview.svg, and report.html."""

from __future__ import annotations

import bisect
import json
import math
import re
import shutil
import statistics
import subprocess
import sys
import tempfile
from array import array
from pathlib import Path
from typing import Any

TAIL_MIN = {"p50": 200, "p95": 2000, "p99": 10000, "p99_9": 100000}
TAIL_P = {"p50": 0.5, "p95": 0.95, "p99": 0.99, "p99_9": 0.999}
ALLOWED_SVG_NS = {
    "http://www.w3.org/2000/svg",
    "http://www.w3.org/1999/xlink",
}
URL_RE = re.compile(r"https?://[^\s\"'<>)]+", re.IGNORECASE)
EMBED_RE = re.compile(
    r'<script[^>]*id="b1-report-data"[^>]*type="application/json"[^>]*>(.*?)</script>',
    re.DOTALL,
)


def _approx_eq(a: float | int | None, b: float | int | None, tol: float = 0.01) -> bool:
    if a is None and b is None:
        return True
    if a is None or b is None:
        return False
    return abs(float(a) - float(b)) <= tol


def _indep_percentile(sorted_vals: list[int], p: float) -> int:
    n = len(sorted_vals)
    rank = max(1, min(n, math.ceil(p * n)))
    return sorted_vals[rank - 1]


def check_offline_safety(html_text: str, svg_text: str) -> list[str]:
    """Ensure report.html and overview.svg contain zero external network URLs."""
    errors: list[str] = []
    # Allow ONLY the W3C SVG XML namespace literal in createElementNS(...) / xmlns="...".
    sanitized_html = re.sub(
        r'(createElementNS\(\s*["\']|xmlns=["\'])http://www\.w3\.org/2000/svg',
        r"\1<svg-ns>",
        html_text,
    )
    html_urls = URL_RE.findall(sanitized_html)
    if html_urls:
        errors.append(f"report.html contains external URL(s): {html_urls[:5]}")
    for pat in (
        r"<script[^>]+src=",
        r"<link[^>]+href=",
        r"@import\b",
        r"url\(\s*['\"]?https?:",
        r"\bfetch\s*\(",
        r"\bXMLHttpRequest\b",
    ):
        if re.search(pat, html_text, re.IGNORECASE):
            errors.append(f"report.html matches forbidden offline pattern: {pat}")
    for url in URL_RE.findall(svg_text):
        cleaned = url.rstrip("/")
        if cleaned not in ALLOWED_SVG_NS and url not in ALLOWED_SVG_NS:
            errors.append(f"overview.svg contains disallowed external URL: {url}")
    return errors


def _load_raw_samples(csv_path: Path) -> tuple[dict[tuple[str, str], tuple[int, array]], list[str]]:
    """Stream raw CSV into compact `array('q')` buffers and verify contiguous 0..N-1 indices."""
    out: dict[tuple[str, str], tuple[int, array]] = {}
    errors: list[str] = []
    bad_keys: set[tuple[str, str]] = set()
    with csv_path.open("r", encoding="utf-8", buffering=1024 * 1024) as fh:
        _header = fh.readline()
        last_key: tuple[str, str] | None = None
        last_arr: array | None = None
        for raw_line in fh:
            if not raw_line or raw_line == "\n" or raw_line == "\r\n":
                continue
            parts = raw_line.rstrip("\r\n").split(",")
            cid = parts[1].strip()
            mode = parts[2].strip()
            bsize = int(parts[3])
            sidx = int(parts[4])
            ns = int(parts[5])
            key = (cid, mode)
            if key == last_key and last_arr is not None:
                if sidx != len(last_arr) and key not in bad_keys:
                    bad_keys.add(key)
                    errors.append(
                        f"{csv_path.name} non-contiguous or duplicate sample_idx for {cid} ({mode})"
                    )
                last_arr.append(ns)
            else:
                entry = out.get(key)
                if entry is None:
                    arr = array("q")
                    out[key] = (bsize, arr)
                else:
                    arr = entry[1]
                if sidx != len(arr) and key not in bad_keys:
                    bad_keys.add(key)
                    errors.append(
                        f"{csv_path.name} non-contiguous or duplicate sample_idx for {cid} ({mode})"
                    )
                arr.append(ns)
                last_key = key
                last_arr = arr
    return out, errors


def verify_run_dir(run_dir: Path, regen_dir: Path | None = None) -> list[str]:
    """Independently recompute metrics from raw files and verify generated report artifacts."""
    errors: list[str] = []
    run_dir = Path(run_dir)
    art_dir = Path(regen_dir) if regen_dir is not None else run_dir

    manifest = json.loads((run_dir / "manifest.json").read_text(encoding="utf-8"))
    validation = json.loads((run_dir / manifest.get("validation_file", "validation.json")).read_text(encoding="utf-8"))
    allocations = json.loads((run_dir / manifest.get("alloc_run_file", "allocations.json")).read_text(encoding="utf-8"))

    html_path = art_dir / "report.html"
    svg_path = art_dir / "overview.svg"
    summary_path = art_dir / "summary.json"
    for p in (html_path, svg_path, summary_path):
        if not p.is_file():
            return [f"Missing generated artifact: {p}"]

    html_text = html_path.read_text(encoding="utf-8")
    svg_text = svg_path.read_text(encoding="utf-8")
    summary_on_disk = json.loads(summary_path.read_text(encoding="utf-8"))

    # 1. Offline safety.
    errors.extend(check_offline_safety(html_text, svg_text))

    # 2. Extract embedded JSON from report.html and verify exact match with summary.json.
    match = EMBED_RE.search(html_text)
    if not match:
        errors.append("Missing <script id='b1-report-data' type='application/json'> in report.html")
        return errors
    embedded = json.loads(match.group(1))
    if embedded != summary_on_disk:
        errors.append("Embedded JSON in report.html does not match summary.json")

    # 2b. Syntax-check inline JS with node if available.
    node_bin = shutil.which("node")
    if node_bin:
        js_matches = re.findall(r"<script(?:\s[^>]*)?>(.*?)</script>", html_text, re.DOTALL)
        # Last <script> without application/json is the report controller.
        for script_body in js_matches:
            stripped = script_body.strip()
            if not stripped or stripped.startswith("{"):
                continue
            with tempfile.NamedTemporaryFile("w", suffix=".js", encoding="utf-8", delete=True) as tf:
                tf.write(script_body)
                tf.flush()
                proc = subprocess.run([node_bin, "--check", tf.name], capture_output=True, text=True, check=False)
                if proc.returncode != 0:
                    errors.append(f"report.html inline JS failed node --check: {proc.stderr.strip()}")

    # 3. Byte-for-byte regeneration check when regen_dir differs from run_dir.
    if regen_dir is not None and Path(regen_dir).resolve() != run_dir.resolve():
        for fname in ("summary.json", "overview.svg", "report.html"):
            orig = run_dir / fname
            regen = Path(regen_dir) / fname
            if orig.is_file() and regen.is_file():
                if orig.read_bytes() != regen.read_bytes():
                    errors.append(f"Regenerated {fname} differs byte-for-byte from {orig}")

    # 4. Load all run meta.json first (tiny), then stream raw CSV one run at a time.
    completeness = manifest.get("completeness", "partial")
    run_ids: list[str] = manifest["timed_run_ids"]
    raw_metas: dict[str, dict[str, Any]] = {}
    for rid in run_ids:
        meta_path = run_dir / "runs" / f"{rid}.meta.json"
        if not meta_path.is_file():
            errors.append(f"Missing required {meta_path}")
            continue
        raw_metas[rid] = json.loads(meta_path.read_text(encoding="utf-8"))

    if not raw_metas:
        errors.append("No timed run metadata loaded")
        return errors

    max_res_ns = max(float(m["clock_resolution_ns"]) for m in raw_metas.values())
    cells = embedded.get("cells", {})

    # Track compact per-cell scalars across runs for the cross-run resolution gate check.
    cell_single_p50s: dict[str, list[float]] = {}
    cell_zero_fracs: dict[str, list[float]] = {}
    cell_has_single: set[str] = set()

    # 5. Stream one run at a time to verify CSV contiguity, meta parity, per-run percentiles,
    #    CCDF, time-order, batch_mean, and sustained metrics with bounded memory.
    for rid in run_ids:
        if rid not in raw_metas:
            continue
        meta = raw_metas[rid]
        csv_path = run_dir / "runs" / f"{rid}.samples.csv"
        if not csv_path.is_file():
            errors.append(f"Missing required {csv_path}")
            continue
        csv_data, csv_errs = _load_raw_samples(csv_path)
        errors.extend(csv_errs)

        meta_cells = {c["cell_id"]: c for c in meta.get("cells", []) if "cell_id" in c}
        for cid, cmeta in meta_cells.items():
            pmode = cmeta.get("measurement_mode")
            exp_n = cmeta.get("sample_count")
            if pmode and (cid, pmode) in csv_data:
                _, arr = csv_data[(cid, pmode)]
                if exp_n is not None and len(arr) != int(exp_n):
                    errors.append(
                        f"{rid}.samples.csv count mismatch for {cid} ({pmode}): "
                        f"{len(arr)} != meta sample_count {exp_n}"
                    )
            elif completeness == "complete" and pmode:
                errors.append(f"{rid}.samples.csv missing primary {pmode} series for {cid}")
            comp_bs = cmeta.get("companion_batch_size")
            comp_n = cmeta.get("companion_sample_count")
            if comp_bs is not None or (comp_n is not None and int(comp_n) > 0):
                if (cid, "batched_mean") not in csv_data:
                    errors.append(f"{rid}.samples.csv missing companion batched_mean for {cid}")
                elif comp_n is not None and int(comp_n) > 0:
                    _, carr = csv_data[(cid, "batched_mean")]
                    if len(carr) != int(comp_n):
                        errors.append(
                            f"{rid}.samples.csv companion count mismatch for {cid}: "
                            f"{len(carr)} != meta companion_sample_count {comp_n}"
                        )

        for cid, cell in cells.items():
            if cell.get("missing") or rid not in cell.get("per_run", {}):
                continue
            r_rep = cell["per_run"][rid]
            rep_res_lim = bool(cell["resolution_limited"])

            if (cid, "single_op") in csv_data:
                cell_has_single.add(cid)
                _, arr = csv_data[(cid, "single_op")]
                vals = sorted(arr)
                n = len(vals)
                zero_cnt = bisect.bisect_right(vals, 0)
                cell_zero_fracs.setdefault(cid, []).append(zero_cnt / n if n else 0.0)
                if n >= TAIL_MIN["p50"]:
                    cell_single_p50s.setdefault(cid, []).append(float(_indep_percentile(vals, 0.5)))

                pct = r_rep["percentiles"]
                if pct["n"] != n:
                    errors.append(f"{cid}/{rid}: n={pct['n']} != {n}")
                if not _approx_eq(pct["raw_min"], vals[0]):
                    errors.append(f"{cid}/{rid}: raw_min={pct['raw_min']} != {vals[0]}")
                if not _approx_eq(pct["raw_max"], vals[-1]):
                    errors.append(f"{cid}/{rid}: raw_max={pct['raw_max']} != {vals[-1]}")
                for pk, prob in TAIL_P.items():
                    if rep_res_lim or n < TAIL_MIN[pk]:
                        if pct[pk] is not None:
                            errors.append(f"{cid}/{rid}: {pk} should be suppressed (None)")
                        if pk not in pct.get("suppressed", {}):
                            errors.append(f"{cid}/{rid}: missing suppressed reason for {pk}")
                    else:
                        exp_v = _indep_percentile(vals, prob)
                        if not _approx_eq(pct[pk], exp_v):
                            errors.append(f"{cid}/{rid}: {pk}={pct[pk]} != {exp_v}")

                ccdf = r_rep.get("ccdf")
                if ccdf:
                    if ccdf["n"] != n:
                        errors.append(f"{cid}/{rid}: ccdf.n={ccdf['n']} != {n}")
                    pts = ccdf["pts"]
                    for i in range(0, len(pts), 2):
                        x_val, cnt_ge = pts[i], pts[i + 1]
                        actual_ge = n - bisect.bisect_left(vals, x_val)
                        if actual_ge != cnt_ge:
                            errors.append(
                                f"{cid}/{rid}: ccdf ({x_val}, {cnt_ge}) != actual count_ge {actual_ge}"
                            )
                            break

                to = r_rep.get("time_order")
                if to:
                    tpts = to["pts"]
                    seen_max = False
                    for i in range(0, len(tpts), 2):
                        sidx, ns = tpts[i], tpts[i + 1]
                        if sidx < 0 or sidx >= n or arr[sidx] != ns:
                            errors.append(
                                f"{cid}/{rid}: time_order ({sidx}, {ns}) not found verbatim in CSV"
                            )
                            break
                        if ns == vals[-1]:
                            seen_max = True
                    if not seen_max:
                        errors.append(f"{cid}/{rid}: time_order missing raw_max={vals[-1]}")

            if (cid, "batched_mean") in csv_data:
                bsize, arr = csv_data[(cid, "batched_mean")]
                exp_mean = sum(ns / bsize for ns in arr) / len(arr)
                got_mean = r_rep["batch_mean"]["mean_ns_per_op"]
                if not _approx_eq(got_mean, exp_mean, tol=0.01):
                    errors.append(f"{cid}/{rid}: batch_mean={got_mean} != {exp_mean:.3f}")

            if (cid, "sustained") in csv_data:
                cpb, arr = csv_data[(cid, "sustained")]
                total_elapsed = sum(arr)
                total_cycles = cpb * len(arr)
                exp_subs = (total_cycles * 66) / (total_elapsed / 1e9) if total_elapsed > 0 else 0.0
                got_subs = r_rep["sustained"]["submissions_per_sec"]
                if not _approx_eq(got_subs, exp_subs, tol=1.0):
                    errors.append(f"{cid}/{rid}: sustained subs/s={got_subs} != {exp_subs:.1f}")
        del csv_data

    # 5b. Verify independent cross-run resolution gate and cross-run medians (never pooled).
    for cid, cell in cells.items():
        if cell.get("missing"):
            continue
        present_runs = [rid for rid in run_ids if rid in cell.get("per_run", {})]
        exp_res_lim = False
        if cid in cell_has_single and cell_single_p50s.get(cid):
            med_p50 = float(statistics.median(cell_single_p50s[cid]))
            if med_p50 < 5.0 * max_res_ns or max(cell_zero_fracs.get(cid, [0.0])) > 0.01:
                exp_res_lim = True
        if cell["resolution_limited"] != exp_res_lim:
            errors.append(
                f"{cid}: resolution_limited={cell['resolution_limited']} != expected {exp_res_lim}"
            )

        for pk in ("p50", "p95", "p99", "p99_9", "raw_min", "raw_max"):
            per_vals = [
                float(cell["per_run"][rid]["percentiles"][pk])
                for rid in present_runs
                if cell["per_run"][rid]["percentiles"][pk] is not None
            ]
            ar = cell["across_runs"][pk]
            if not per_vals:
                if ar["median"] is not None:
                    errors.append(f"{cid}: across_runs.{pk}.median should be None")
            else:
                if not _approx_eq(ar["median"], statistics.median(per_vals), tol=0.01):
                    errors.append(f"{cid}: across_runs.{pk}.median mismatch")
                if not _approx_eq(ar["min"], min(per_vals), tol=0.01):
                    errors.append(f"{cid}: across_runs.{pk}.min mismatch")
                if not _approx_eq(ar["max"], max(per_vals), tol=0.01):
                    errors.append(f"{cid}: across_runs.{pk}.max mismatch")

    # 6. Verify paired deltas recompute cleanly within same boundary & run.
    for eff in embedded.get("ranked_effects", []):
        ca = cells[eff["cell_a"]]
        cb = cells[eff["cell_b"]]
        if ca["boundary"] != cb["boundary"]:
            errors.append(f"Paired effect crosses boundary: {eff['label']}")
            continue
        metric = eff["metric"]
        ds = []
        for row in eff["per_run"]:
            rid = row["run_id"]
            if metric == "batch_mean_ns":
                va = ca["per_run"][rid]["batch_mean"]["mean_ns_per_op"]
                vb = cb["per_run"][rid]["batch_mean"]["mean_ns_per_op"]
            else:
                va = ca["per_run"][rid]["percentiles"][metric]
                vb = cb["per_run"][rid]["percentiles"][metric]
            if not _approx_eq(row["delta"], float(vb) - float(va), tol=0.01):
                errors.append(f"Paired delta mismatch for {eff['label']} ({rid})")
            ds.append(float(vb) - float(va))
        if ds and not _approx_eq(eff["median_delta"], statistics.median(ds), tol=0.01):
            errors.append(f"Median delta mismatch for {eff['label']}")

    # 7. Verify allocation / D080 fidelity across BOTH single_op and d080_steady_trace modes.
    raw_alloc_by_key: dict[tuple[str, str], dict[str, Any]] = {}
    for rec in allocations.get("cells", []):
        cid = rec.get("cell_id")
        if cid:
            raw_alloc_by_key[(cid, str(rec.get("mode", "single_op")))] = rec
    for row in embedded.get("allocations_summary", {}).get("d080_matrix", []):
        cid = row["cell_id"]
        if (cid, "single_op") in raw_alloc_by_key:
            ra = raw_alloc_by_key[(cid, "single_op")]
            if row["alloc_calls_per_op"] != ra.get("alloc_calls_per_op"):
                errors.append(f"D080 single_op alloc mismatch for {cid}")
            if row["free_calls_per_op"] != ra.get("free_calls_per_op", 0):
                errors.append(f"D080 single_op free mismatch for {cid}")
        if (cid, "d080_steady_trace") in raw_alloc_by_key:
            st_raw = raw_alloc_by_key[(cid, "d080_steady_trace")]
            st_emb = row.get("steady_trace")
            if st_emb is None:
                errors.append(f"D080 steady_trace missing in report for {cid}")
            elif st_emb.get("alloc_calls_per_op") != st_raw.get("alloc_calls_per_op"):
                errors.append(f"D080 steady_trace alloc mismatch for {cid}")

    # 7b. Verify batch digest integrity files (mandatory for every timed run).
    for rid in run_ids:
        bpath = run_dir / "runs" / f"{rid}.batches.json"
        if not bpath.is_file():
            errors.append(f"Missing required {rid}.batches.json: {bpath}")
            continue
        bdoc = json.loads(bpath.read_text(encoding="utf-8"))
        if bdoc.get("run_id") != rid:
            errors.append(f"{rid}.batches.json run_id mismatch: {bdoc.get('run_id')!r}")
        counts_by_cell: dict[str, int] = {}
        for rec in bdoc.get("batches", []):
            bcid = rec.get("cell_id", "")
            counts_by_cell[bcid] = counts_by_cell.get(bcid, 0) + 1
            if not rec.get("digest_ok") or not rec.get("counts_ok"):
                errors.append(f"{rid}.batches.json failed check for {bcid} batch={rec.get('batch_idx')}")
            exp_d = rec.get("expected_work_digest")
            obs_d = rec.get("observed_work_digest")
            if exp_d != obs_d:
                errors.append(f"{rid}.batches.json digest mismatch for {bcid}: {obs_d} != {exp_d}")
            if exp_d not in (None, "0x0000000000000000") and obs_d in (None, "0x0000000000000000"):
                errors.append(f"{rid}.batches.json zero observed digest for {bcid}")
        if rid in raw_metas:
            for cmeta in raw_metas[rid].get("cells", []):
                cid = cmeta.get("cell_id")
                exp_tot = cmeta.get("batch_verifications_total")
                if cid and exp_tot is not None and counts_by_cell.get(cid, 0) != int(exp_tot):
                    errors.append(
                        f"{rid}.batches.json record count mismatch for {cid}: "
                        f"{counts_by_cell.get(cid, 0)} != meta {exp_tot}"
                    )

    # 8. Verify overview.svg embeds expected pilot/baseline badge, commit, run IDs, and D080 badge.
    expected_badge = "B1 PILOT" if manifest.get("run_kind") != "full" else "B1.3 BASELINE"
    if expected_badge not in svg_text:
        errors.append(f"overview.svg missing expected badge: {expected_badge!r}")
    commit_short = str(manifest.get("production_baseline_commit", ""))[:7]
    if commit_short and commit_short not in svg_text:
        errors.append(f"overview.svg missing commit short SHA: {commit_short!r}")
    for rid in run_ids:
        if rid not in svg_text:
            errors.append(f"overview.svg missing run ID: {rid!r}")
    d080_ok = bool(allocations.get("d080_passed")) and all(
        bool(c.get("passed")) for c in allocations.get("controls", [])
    )
    expected_d080 = "D080 PASS" if d080_ok else "D080 FAIL"
    if expected_d080 not in svg_text:
        errors.append(f"overview.svg missing expected D080 badge: {expected_d080!r}")
    if validation.get("passed") != embedded.get("validation_summary", {}).get("passed"):
        errors.append("validation_summary.passed mismatch")
    sust = embedded.get("sustained")
    if sust and sust.get("submissions_per_sec", {}).get("median") is not None:
        exp_sub_txt = f"{sust['submissions_per_sec']['median']:,.0f} sub/s"
        if exp_sub_txt not in svg_text:
            errors.append(f"overview.svg missing sustained throughput text: {exp_sub_txt!r}")

    return errors


def main(argv: list[str] | None = None) -> int:
    args = sys.argv[1:] if argv is None else argv
    if len(args) not in (1, 2):
        print("Usage: python3 benchmarks/report/verify_fidelity.py <run_dir> [<regen_dir>]", file=sys.stderr)
        return 2
    run_dir = Path(args[0])
    regen_dir = Path(args[1]) if len(args) == 2 else None
    errors = verify_run_dir(run_dir, regen_dir)
    if errors:
        print(f"FIDELITY FAILED ({len(errors)} error(s)):", file=sys.stderr)
        for err in errors:
            print(f"  - {err}", file=sys.stderr)
        return 1
    print(f"FIDELITY OK: {run_dir}" + (f" (regen={regen_dir} byte-for-byte identical)" if regen_dir else ""))
    return 0


if __name__ == "__main__":
    sys.exit(main())
