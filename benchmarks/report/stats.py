"""Statistical engine, schema validator, decision cards, and cost estimator for Gojupa B1."""

from __future__ import annotations

import bisect
import csv
import json
import math
import statistics
from array import array
from collections import defaultdict
from pathlib import Path
from typing import Any, Sequence

SCHEMA_VERSION = "gojupa.b1.v1"
EXPECTED_GENERATOR_VERSION = "b1_gen_v1"
PRODUCTION_BASELINE_COMMIT = "4877175af5ba3b053b3c92987b62d76e62effa6f"
FROZEN_TEST_COMMIT = "5d4256786222e2c62def3df747475bbd3fce9ee9"
DEFAULT_EXPECTED_CELL_COUNT = 278

TAIL_MIN_SAMPLES: dict[str, int] = {
    "p50": 200,
    "p95": 2000,
    "p99": 10000,
    "p99_9": 100000,
}

TAIL_PROBS: dict[str, float] = {
    "p50": 0.5,
    "p95": 0.95,
    "p99": 0.99,
    "p99_9": 0.999,
}

VALID_MODES = {"single_op", "batched_mean", "sustained"}
REQUIRED_CSV_COLUMNS = [
    "run_id",
    "cell_id",
    "mode",
    "batch_size",
    "sample_idx",
    "elapsed_ns",
]

# Sustained cycle fixed counts from docs/specifications/b1-contract.md.
SUSTAINED_SUBMISSIONS_PER_CYCLE = 66
SUSTAINED_EXECUTIONS_PER_CYCLE = 64
SUSTAINED_FILLS_PER_CYCLE = 128
SUSTAINED_TRADES_PER_CYCLE = 64
SUSTAINED_DEPTH_UPDATES_PER_CYCLE = 72
SUSTAINED_PRIVATE_EVENTS_PER_CYCLE = 128
SUSTAINED_PUBLIC_EVENTS_PER_CYCLE = 136


class ValidationError(ValueError):
    """Raised when benchmark inputs violate the gojupa.b1.v1 contract."""


def parse_cell_id(cell_id: str) -> dict[str, Any]:
    """Parse `<group>__<boundary>__<variant>__<side>__<params>` into structured fields."""
    parts = cell_id.split("__")
    if len(parts) != 5:
        return {
            "cell_id": cell_id,
            "group": parts[0] if len(parts) > 0 else "unknown",
            "boundary": parts[1] if len(parts) > 1 else "unknown",
            "variant": parts[2] if len(parts) > 2 else "unknown",
            "side": parts[3] if len(parts) > 3 else "both",
            "params_raw": parts[4] if len(parts) > 4 else "",
            "params": {},
        }
    group, boundary, variant, side, params_raw = parts
    params: dict[str, int | str] = {}
    if params_raw:
        for token in params_raw.split("_"):
            if "=" in token:
                key, val = token.split("=", 1)
                try:
                    params[key] = int(val)
                except ValueError:
                    params[key] = val
            else:
                params.setdefault("tag", token)
    return {
        "cell_id": cell_id,
        "group": group,
        "boundary": boundary,
        "variant": variant,
        "side": side,
        "params_raw": params_raw,
        "params": params,
    }


def is_d080_cell(parsed: dict[str, Any]) -> bool:
    """Return True iff cell belongs to the 43-cell D080 zero-allocation matrix."""
    group = parsed["group"]
    boundary = parsed["boundary"]
    if group == "q6_ladder_reads" and boundary == "ladder":
        return True
    if group == "q1_match_state" and boundary == "ladder":
        return True
    return False


def is_key_decision_cell(parsed: dict[str, Any]) -> bool:
    """Identify high-priority cells that receive higher-resolution chart payloads."""
    group = parsed["group"]
    if group in {"q2_sweep_grid", "q3_buffers", "q4_routing", "sustained_throughput"}:
        return True
    params = parsed["params"]
    if group in {"q1_insert", "q1_match_state"} and params.get("P") in {64, 256}:
        return True
    if group == "q5_observation" and (
        params.get("N") == 4096 or parsed["variant"] == "recorder_clear"
    ):
        return True
    return False


def nearest_rank_percentile(sorted_vals: list[int | float], p: float) -> float:
    """Compute exact 1-indexed nearest-rank percentile on a non-empty sorted list.

    rank = max(1, min(n, math.ceil(p * n))), never linearly interpolated.
    """
    n = len(sorted_vals)
    if n == 0:
        raise ValueError("Cannot compute percentile of empty sequence")
    if not (0.0 < p <= 1.0):
        raise ValueError(f"Percentile probability must be in (0, 1], got {p}")
    rank = max(1, min(n, math.ceil(p * n)))
    return float(sorted_vals[rank - 1])


def _clean_number(val: int | float) -> int | float:
    if isinstance(val, int):
        return val
    if isinstance(val, float) and math.isfinite(val) and val.is_integer():
        return int(val)
    return val


def compute_percentiles(
    vals: Sequence[int | float],
    *,
    sorted_vals: list[int | float] | None = None,
) -> dict[str, Any]:
    """Compute nearest-rank percentiles gated by upper-tail support (>=100 expected)."""
    n = len(vals)
    suppressed: dict[str, str] = {}
    out: dict[str, Any] = {
        "n": n,
        "raw_min": None,
        "raw_max": None,
        "mean": None,
        "p50": None,
        "p95": None,
        "p99": None,
        "p99_9": None,
        "suppressed": suppressed,
    }
    if n == 0:
        for key, min_n in TAIL_MIN_SAMPLES.items():
            suppressed[key] = f"n=0<{min_n}"
        return out

    svals = sorted(vals) if sorted_vals is None else sorted_vals
    out["raw_min"] = _clean_number(svals[0])
    out["raw_max"] = _clean_number(svals[-1])
    out["mean"] = sum(svals) / n

    for key, prob in TAIL_PROBS.items():
        min_n = TAIL_MIN_SAMPLES[key]
        if n < min_n:
            out[key] = None
            suppressed[key] = f"n={n}<{min_n}"
        else:
            rank = max(1, min(n, math.ceil(prob * n)))
            out[key] = _clean_number(svals[rank - 1])
    return out


def summarize_metric_across_runs(
    per_run_values: list[tuple[str, int | float | None]],
) -> dict[str, Any]:
    """Summarize per-run estimates using median and [min, max], never pooling raw samples."""
    valid_vals = [float(v) for _, v in per_run_values if v is not None]
    if not valid_vals:
        return {
            "valid_runs": 0,
            "median": None,
            "min": None,
            "max": None,
            "spread": None,
        }
    lo = min(valid_vals)
    hi = max(valid_vals)
    med = statistics.median(valid_vals)
    return {
        "valid_runs": len(valid_vals),
        "median": _clean_number(round(med, 3)),
        "min": _clean_number(round(lo, 3)),
        "max": _clean_number(round(hi, 3)),
        "spread": _clean_number(round(hi - lo, 3)),
    }


def compute_paired_delta(
    cell_a: dict[str, Any],
    cell_b: dict[str, Any],
    metric: str = "p50",
    *,
    label: str | None = None,
    group: str | None = None,
    confounder: str = "",
    next_experiment: str = "",
) -> dict[str, Any]:
    """Compute paired delta B - A strictly within the same boundary and same run."""
    boundary_a = cell_a.get("boundary")
    boundary_b = cell_b.get("boundary")
    if boundary_a != boundary_b:
        raise ValueError(
            f"Cross-boundary paired delta forbidden: {cell_a.get('cell_id')} ({boundary_a}) "
            f"vs {cell_b.get('cell_id')} ({boundary_b})"
        )

    runs_a = cell_a.get("per_run", {})
    runs_b = cell_b.get("per_run", {})
    shared_run_ids = [rid for rid in cell_a.get("run_order", list(runs_a.keys())) if rid in runs_b]

    def _extract(entry: dict[str, Any], key: str) -> float | None:
        if key == "batch_mean_ns":
            bm = entry.get("batch_mean")
            return None if not bm else bm.get("mean_ns_per_op")
        pct = entry.get("percentiles", {})
        val = pct.get(key)
        return None if val is None else float(val)

    # Automatically fall back to batch_mean_ns only when both cells use batched_mean.
    effective_metric = metric
    if metric == "p50" and (
        cell_a.get("effective_mode") == "batched_mean"
        or cell_b.get("effective_mode") == "batched_mean"
    ):
        if (
            cell_a.get("effective_mode") == "batched_mean"
            and cell_b.get("effective_mode") == "batched_mean"
        ):
            effective_metric = "batch_mean_ns"

    deltas: list[dict[str, Any]] = []
    vals_a: list[float] = []
    vals_b: list[float] = []
    for rid in shared_run_ids:
        va = _extract(runs_a[rid], effective_metric)
        vb = _extract(runs_b[rid], effective_metric)
        if va is None or vb is None:
            continue
        vals_a.append(va)
        vals_b.append(vb)
        deltas.append({"run_id": rid, "a": round(va, 3), "b": round(vb, 3), "delta": round(vb - va, 3)})

    if not deltas:
        return {
            "label": label or f"{cell_b['cell_id']} - {cell_a['cell_id']}",
            "group": group or cell_a.get("group", "unknown"),
            "boundary": boundary_a,
            "cell_a": cell_a["cell_id"],
            "cell_b": cell_b["cell_id"],
            "metric": effective_metric,
            "per_run": [],
            "valid_runs": 0,
            "median_delta": None,
            "min_delta": None,
            "max_delta": None,
            "spread_a": None,
            "spread_b": None,
            "direction_consistent": False,
            "exceeds_run_spread": False,
            "confounder": confounder,
            "next_experiment": next_experiment,
        }

    raw_deltas = [d["delta"] for d in deltas]
    med_delta = float(statistics.median(raw_deltas))
    min_delta = min(raw_deltas)
    max_delta = max(raw_deltas)
    spread_a = max(vals_a) - min(vals_a)
    spread_b = max(vals_b) - min(vals_b)
    nonzero = [d for d in raw_deltas if d != 0]
    direction_consistent = bool(nonzero) and (
        all(d > 0 for d in nonzero) or all(d < 0 for d in nonzero)
    )
    exceeds_run_spread = abs(med_delta) > max(spread_a, spread_b)
    return {
        "label": label or f"{cell_b['cell_id']} - {cell_a['cell_id']}",
        "group": group or cell_a.get("group", "unknown"),
        "boundary": boundary_a,
        "cell_a": cell_a["cell_id"],
        "cell_b": cell_b["cell_id"],
        "metric": effective_metric,
        "per_run": deltas,
        "valid_runs": len(deltas),
        "median_delta": round(med_delta, 3),
        "min_delta": round(min_delta, 3),
        "max_delta": round(max_delta, 3),
        "spread_a": round(spread_a, 3),
        "spread_b": round(spread_b, 3),
        "direction_consistent": direction_consistent,
        "exceeds_run_spread": exceeds_run_spread,
        "confounder": confounder,
        "next_experiment": next_experiment,
    }


def build_ccdf_payload(
    vals: Sequence[int],
    *,
    key_cell: bool = False,
    is_batched: bool = False,
    batch_size: int = 1,
    sorted_vals: list[int] | None = None,
) -> dict[str, Any]:
    """Build exact unsmoothed CCDF payload using integer `[raw_elapsed_ns, count_ge]` pairs.

    `count_ge` is the exact integer number of samples >= `raw_elapsed_ns`, so exceedance
    probability `count_ge / n` is exact with no floating-point rounding or smoothing.
    """
    n = len(vals)
    if n == 0:
        return {"n": 0, "batch_size": batch_size, "pts": []}

    svals = sorted(vals) if sorted_vals is None else sorted_vals
    max_unique = 20 if is_batched else (44 if key_cell else 20)
    log_points = 12 if is_batched else (22 if key_cell else 12)
    tail_exact = 5 if is_batched else (10 if key_cell else 5)

    # First occurrence index for each unique value gives exact exceedance count (n - idx).
    unique_starts: list[tuple[int, int]] = []
    prev = None
    for idx, v in enumerate(svals):
        if v != prev:
            unique_starts.append((v, n - idx))
            prev = v

    if len(unique_starts) <= max_unique:
        chosen = unique_starts
    else:
        chosen_indices: set[int] = {0, len(unique_starts) - 1}
        # Always include exact tail values at the top end (raw_max included above).
        for idx in range(max(0, len(unique_starts) - tail_exact), len(unique_starts)):
            chosen_indices.add(idx)

        # Log-spaced exceedance probabilities from 1.0 down to 1/n.
        min_prob = 1.0 / n
        for i in range(log_points):
            frac = i / max(1, log_points - 1)
            prob = math.exp(math.log(1.0) * (1.0 - frac) + math.log(min_prob) * frac)
            target_rank = max(0, min(n - 1, n - max(1, round(prob * n))))
            val = svals[target_rank]
            pos = bisect.bisect_left(unique_starts, (val, 0))
            if pos >= len(unique_starts):
                pos = len(unique_starts) - 1
            chosen_indices.add(pos)

        # Always include exact nearest-rank supported percentile locations.
        for key, prob in TAIL_PROBS.items():
            if n >= TAIL_MIN_SAMPLES[key]:
                rank = max(1, min(n, math.ceil(prob * n)))
                val = svals[rank - 1]
                pos = bisect.bisect_left(unique_starts, (val, 0))
                if pos < len(unique_starts):
                    chosen_indices.add(pos)

        chosen = [unique_starts[i] for i in sorted(chosen_indices)]

    pts: list[int] = []
    for v, cnt in chosen:
        pts.append(int(v))
        pts.append(int(cnt))
    return {"n": n, "batch_size": batch_size, "pts": pts}


def build_time_order_payload(
    indexed_vals: Sequence[int] | list[tuple[int, int]],
    *,
    key_cell: bool = False,
    is_batched: bool = False,
    batch_size: int = 1,
    sorted_vals: list[int] | None = None,
) -> dict[str, Any]:
    """Build unsmoothed raw `[sample_idx, elapsed_ns]` scatter pairs with stride + outliers."""
    n = len(indexed_vals)
    if n == 0:
        return {"n": 0, "batch_size": batch_size, "pts": []}

    max_stride = 14 if is_batched else (22 if key_cell else 10)
    max_outliers = 5 if is_batched else (10 if key_cell else 5)
    selected: dict[int, int] = {}

    if isinstance(indexed_vals[0], tuple):
        ordered = sorted(indexed_vals, key=lambda pair: pair[0])  # type: ignore[arg-type]
        if n <= max_stride + max_outliers:
            for idx, val in ordered:
                selected[idx] = val
        else:
            for i in range(max_stride):
                pos = round(i * (n - 1) / max(1, max_stride - 1))
                idx, val = ordered[pos]
                selected[idx] = val
            sorted_by_val = sorted(ordered, key=lambda pair: (pair[1], pair[0]))
            p98_rank = max(1, min(n, math.ceil(0.98 * n)))
            p98_val = sorted_by_val[p98_rank - 1][1]
            above = [pair for pair in sorted_by_val if pair[1] > p98_val]
            if not above:
                above = [sorted_by_val[-1]]
            for idx, val in above[-max_outliers:]:
                selected[idx] = val
            max_idx, max_val = sorted_by_val[-1]
            selected[max_idx] = max_val
    else:
        # Fast contiguous 0..n-1 sequence path (e.g. array('q')): avoids sorting 100k tuples.
        vals = indexed_vals  # type: ignore[assignment]
        if n <= max_stride + max_outliers:
            for idx, val in enumerate(vals):
                selected[idx] = int(val)
        else:
            for i in range(max_stride):
                pos = round(i * (n - 1) / max(1, max_stride - 1))
                selected[pos] = int(vals[pos])

            svals = sorted(vals) if sorted_vals is None else sorted_vals
            p98_rank = max(1, min(n, math.ceil(0.98 * n)))
            p98_val = svals[p98_rank - 1]
            raw_max = svals[-1]
            above_pairs: list[tuple[int, int]] = []
            max_idx = 0
            for idx, v in enumerate(vals):
                iv = int(v)
                if iv > p98_val:
                    above_pairs.append((idx, iv))
                if iv == raw_max:
                    max_idx = idx
            if above_pairs:
                above_pairs.sort(key=lambda pair: (pair[1], pair[0]))
                for idx, val in above_pairs[-max_outliers:]:
                    selected[idx] = val
                selected[above_pairs[-1][0]] = above_pairs[-1][1]
            else:
                selected[max_idx] = int(raw_max)

    pts: list[int] = []
    for idx in sorted(selected.keys()):
        pts.append(int(idx))
        pts.append(int(selected[idx]))
    return {"n": n, "batch_size": batch_size, "pts": pts}


def _load_json(path: Path, label: str) -> dict[str, Any]:
    if not path.is_file():
        raise ValidationError(f"Missing required {label}: {path}")
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except json.JSONDecodeError as exc:
        raise ValidationError(f"Malformed JSON in {label} ({path}): {exc}") from exc
    if not isinstance(data, dict):
        raise ValidationError(f"Expected JSON object in {label} ({path})")
    if data.get("schema_version") != SCHEMA_VERSION:
        raise ValidationError(
            f"Incompatible schema_version in {label} ({path}): "
            f"got {data.get('schema_version')!r}, expected {SCHEMA_VERSION!r}"
        )
    return data


def _parse_int_field(raw: str | None, field: str, path: Path, line_no: int) -> int:
    if raw is None or raw == "":
        raise ValidationError(f"Empty {field} at {path}:{line_no}")
    stripped = raw.strip()
    if stripped.startswith("-"):
        raise ValidationError(f"Negative {field}={stripped!r} at {path}:{line_no}")
    if not stripped.isdigit():
        raise ValidationError(f"Non-integer {field}={stripped!r} at {path}:{line_no}")
    return int(stripped)


def _load_samples_csv(
    path: Path, expected_run_id: str
) -> dict[tuple[str, str], dict[str, Any]]:
    """Load raw integer CSV samples into compact `array('q')` buffers grouped by `(cell_id, mode)`.

    Validates exact header, integer fields, consistent `batch_size`, and unique contiguous
    `0..N-1` `sample_idx` ordering on the fly to keep peak memory bounded on 46M+ row B1.3 runs.
    """
    if not path.is_file():
        raise ValidationError(f"Missing required samples CSV: {path}")

    grouped: dict[tuple[str, str], dict[str, Any]] = {}
    valid_modes = VALID_MODES
    with path.open("r", encoding="utf-8", buffering=1024 * 1024) as fh:
        header_line = fh.readline()
        if not header_line:
            raise ValidationError(f"Invalid CSV header in {path}: empty file")
        header = header_line.rstrip("\r\n").split(",")
        if header != REQUIRED_CSV_COLUMNS:
            raise ValidationError(
                f"Invalid CSV header in {path}: got {header!r}, "
                f"expected {REQUIRED_CSV_COLUMNS!r}"
            )
        line_no = 1
        last_key: tuple[str, str] | None = None
        last_bucket: dict[str, Any] | None = None
        last_vals: array | None = None
        last_bs = -1

        for raw_line in fh:
            line_no += 1
            if not raw_line or raw_line == "\n" or raw_line == "\r\n":
                continue
            parts = raw_line.rstrip("\r\n").split(",")
            if len(parts) != 6:
                raise ValidationError(f"Malformed CSV row at {path}:{line_no}")
            run_id = parts[0].strip()
            if run_id != expected_run_id:
                raise ValidationError(
                    f"CSV run_id mismatch at {path}:{line_no}: "
                    f"got {run_id!r}, expected {expected_run_id!r}"
                )
            cell_id = parts[1].strip()
            if not cell_id:
                raise ValidationError(f"Empty cell_id at {path}:{line_no}")
            mode = parts[2].strip()
            if mode not in valid_modes:
                raise ValidationError(f"Invalid mode {mode!r} at {path}:{line_no}")

            bs_s = parts[3].strip()
            idx_s = parts[4].strip()
            ns_s = parts[5].strip()
            if not bs_s.isdigit():
                _parse_int_field(bs_s, "batch_size", path, line_no)
            if not idx_s.isdigit():
                _parse_int_field(idx_s, "sample_idx", path, line_no)
            if not ns_s.isdigit():
                _parse_int_field(ns_s, "elapsed_ns", path, line_no)

            batch_size = int(bs_s)
            if batch_size < 1:
                raise ValidationError(f"batch_size < 1 at {path}:{line_no}")
            sample_idx = int(idx_s)
            elapsed_ns = int(ns_s)

            key = (cell_id, mode)
            if key == last_key and last_vals is not None:
                if batch_size != last_bs:
                    raise ValidationError(
                        f"Inconsistent batch_size for {cell_id}/{mode} at {path}:{line_no}: "
                        f"got {batch_size}, previous {last_bs}"
                    )
                if sample_idx != len(last_vals):
                    raise ValidationError(
                        f"Non-contiguous or duplicate sample_idx in {path} for {cell_id} ({mode}) "
                        f"at line {line_no}: got {sample_idx}, expected {len(last_vals)}"
                    )
                last_vals.append(elapsed_ns)
            else:
                bucket = grouped.get(key)
                if bucket is None:
                    vals_arr = array("q")
                    bucket = {"batch_size": batch_size, "vals": vals_arr}
                    grouped[key] = bucket
                else:
                    if bucket["batch_size"] != batch_size:
                        raise ValidationError(
                            f"Inconsistent batch_size for {cell_id}/{mode} at {path}:{line_no}: "
                            f"got {batch_size}, previous {bucket['batch_size']}"
                        )
                    vals_arr = bucket["vals"]
                if sample_idx != len(vals_arr):
                    raise ValidationError(
                        f"Non-contiguous or duplicate sample_idx in {path} for {cell_id} ({mode}) "
                        f"at line {line_no}: got {sample_idx}, expected {len(vals_arr)}"
                    )
                vals_arr.append(elapsed_ns)
                last_key = key
                last_bucket = bucket
                last_vals = vals_arr
                last_bs = batch_size
    return grouped


def _check_required_keys(data: dict[str, Any], keys: list[str], label: str) -> None:
    missing = [k for k in keys if k not in data]
    if missing:
        raise ValidationError(f"Missing required keys in {label}: {missing}")


def _check_compat(
    ref: dict[str, Any], candidate: dict[str, Any], label: str
) -> None:
    for field in ("schema_version", "production_baseline_commit", "generator_version", "seed"):
        if field in candidate and field in ref and candidate[field] != ref[field]:
            raise ValidationError(
                f"Incompatible {field} in {label}: "
                f"got {candidate[field]!r}, expected {ref[field]!r}"
            )


def validate_full_campaign(
    seed: int, completeness: str, expected_cells: int, validation: dict[str, Any],
    allocation: dict[str, Any], runs: list[dict[str, Any]],
) -> None:
    """Apply B1 contract section 6 at both manifest creation and report load."""
    def require(ok: bool, reason: str) -> None:
        if not ok:
            raise ValidationError(f"B1.3 requires {reason}. Use --run-kind pilot for reduced runs.")

    require(completeness == "complete" and len(runs) >= 5, "at least five complete runs")
    require(seed == 42, "seed 42")
    ids = {c.get("cell_id") for c in validation.get("cells", [])}
    require(expected_cells == len(ids) == DEFAULT_EXPECTED_CELL_COUNT and None not in ids
            and validation.get("passed") is True, "all 278 validated cells")
    require(allocation.get("d080_passed") is True and bool(allocation.get("controls"))
            and all(c.get("passed") is True for c in allocation["controls"]),
            "passing allocation controls and D080")
    seen = set()
    for run in runs:
        index = run.get("run_index")
        require(type(index) is int and index not in seen and run.get("order_seed") == seed + index,
                "distinct run indices and corresponding order seeds")
        seen.add(index)
        require(run.get("status") == "ok" and run.get("seed") == seed, "successful seed-42 runs")
        cfg = run.get("config")
        require(isinstance(cfg, dict) and cfg == runs[0].get("config"), "matching run configurations")
        require(cfg.get("companion_batches") is True, "companion batches enabled")
        for key, floor in (("samples", 10000), ("sweep_samples", 100000), ("warmup", 1000),
                           ("batch_samples", 500), ("sustained_batches", 5),
                           ("sustained_seconds", 1.0)):
            value = cfg.get(key)
            require(type(value) in (float, int) and value >= floor, f"{key} >= {floor}")
        cells = run.get("cells", [])
        require(len(cells) == len(ids) and {c.get("cell_id") for c in cells} == ids,
                "every validated cell in each run")
        sustained = [c for c in cells if c.get("measurement_mode") == "sustained"]
        require(len(sustained) == 1, "one sustained workload per run")
        batches = (sustained[0].get("sustained_metrics") or {}).get("batches", [])
        require(len(batches) == cfg["sustained_batches"]
                and all(b.get("batch_elapsed_ns", 0) >= 10**9 for b in batches),
                "at least one measured second per sustained batch")


def _load_run_dir_metadata(run_dir: Path) -> dict[str, Any]:
    """Load and validate manifest, validation, allocations, and all run meta.json files."""
    run_dir = Path(run_dir)
    manifest = _load_json(run_dir / "manifest.json", "manifest.json")
    _check_required_keys(
        manifest,
        [
            "schema_version",
            "run_kind",
            "completeness",
            "generator_version",
            "seed",
            "production_baseline_commit",
            "timed_run_ids",
        ],
        "manifest.json",
    )

    if manifest["run_kind"] not in ("pilot", "full"):
        raise ValidationError("Unknown campaign kind")
    completeness = manifest["completeness"]
    if completeness not in {"complete", "partial"}:
        raise ValidationError(f"Invalid manifest completeness: {completeness!r}")
    timed_run_ids = manifest["timed_run_ids"]
    if not isinstance(timed_run_ids, list) or len(timed_run_ids) == 0:
        raise ValidationError("manifest.json timed_run_ids must be a non-empty list")
    if len(set(timed_run_ids)) != len(timed_run_ids):
        raise ValidationError("manifest.json contains duplicate timed_run_ids")

    failed_runs = manifest.get("failed_runs", [])
    if not isinstance(failed_runs, list):
        raise ValidationError("manifest.json failed_runs must be a list")
    if completeness == "complete" and failed_runs:
        raise ValidationError(
            f"manifest.json claims completeness='complete' but has failed_runs: {failed_runs}"
        )

    validation_file = manifest.get("validation_file", "validation.json")
    validation = _load_json(run_dir / validation_file, validation_file)
    _check_required_keys(validation, ["schema_version", "passed", "cells"], validation_file)
    _check_compat(manifest, validation, validation_file)
    if completeness == "complete" and validation.get("passed") is not True:
        raise ValidationError(
            f"completeness='complete' violated: {validation_file} has passed={validation.get('passed')!r}"
        )

    alloc_file = manifest.get("alloc_run_file", "allocations.json")
    allocations = _load_json(run_dir / alloc_file, alloc_file)
    _check_required_keys(
        allocations,
        ["schema_version", "coverage_statement", "controls", "d080_passed", "cells"],
        alloc_file,
    )
    _check_compat(manifest, allocations, alloc_file)
    controls = allocations.get("controls")
    if not isinstance(controls, list) or not controls:
        raise ValidationError(f"{alloc_file} must contain a non-empty controls list")
    if completeness == "complete":
        failed_controls = [c.get("name", "?") for c in controls if c.get("passed") is not True]
        if failed_controls:
            raise ValidationError(
                f"completeness='complete' violated: allocation self-controls failed: {failed_controls}"
            )

    expected_cells_from_validation = [c["cell_id"] for c in validation["cells"] if "cell_id" in c]
    expected_cell_ids = manifest.get("expected_cell_ids") or expected_cells_from_validation
    expected_cell_count = manifest.get("expected_cell_count", len(expected_cell_ids))
    if completeness == "complete" and expected_cell_count > len(expected_cell_ids):
        raise ValidationError(
            f"completeness='complete' requires {expected_cell_count} expected cells, "
            f"but only {len(expected_cell_ids)} are listed in validation/manifest"
        )

    runs_dir = run_dir / "runs"
    run_metas: dict[str, dict[str, Any]] = {}
    for rid in timed_run_ids:
        meta_path = runs_dir / f"{rid}.meta.json"
        meta = _load_json(meta_path, f"{rid}.meta.json")
        _check_required_keys(
            meta,
            ["schema_version", "run_id", "run_index", "status", "clock_resolution_ns", "cells"],
            f"{rid}.meta.json",
        )
        if meta["run_id"] != rid:
            raise ValidationError(
                f"Run ID mismatch in {meta_path}: got {meta['run_id']!r}, expected {rid!r}"
            )
        _check_compat(manifest, meta, f"{rid}.meta.json")
        if meta["status"] != "ok" and completeness == "complete":
            raise ValidationError(
                f"completeness='complete' violated: run {rid} has status={meta['status']!r}"
            )
        res_ns = meta["clock_resolution_ns"]
        if not isinstance(res_ns, (int, float)) or res_ns <= 0:
            raise ValidationError(f"Invalid clock_resolution_ns in {meta_path}: {res_ns!r}")

        meta_cells_list = meta.get("cells")
        if not isinstance(meta_cells_list, list):
            raise ValidationError(f"{rid}.meta.json cells must be a list")
        cell_meta_map = _index_cell_meta(meta)
        if len(cell_meta_map) != len(meta_cells_list):
            raise ValidationError(f"{rid}.meta.json contains duplicate or missing cell_id entries")
        if completeness == "complete":
            missing_meta_cells = [cid for cid in expected_cell_ids if cid not in cell_meta_map]
            if missing_meta_cells:
                preview = ", ".join(missing_meta_cells[:5])
                raise ValidationError(
                    f"completeness='complete' violated in run {rid}: "
                    f"{len(missing_meta_cells)} missing meta.json cells (e.g. {preview})"
                )
        run_metas[rid] = meta

    if manifest["run_kind"] == "full":
        validate_full_campaign(
            manifest["seed"],
            completeness,
            expected_cell_count,
            validation,
            allocations,
            list(run_metas.values()),
        )

    return {
        "run_dir": str(run_dir),
        "manifest": manifest,
        "validation": validation,
        "allocations": allocations,
        "run_metas": run_metas,
        "expected_cell_ids": expected_cell_ids,
        "expected_cell_count": expected_cell_count,
        "completeness": completeness,
    }


def _load_and_validate_single_run(
    run_dir: Path,
    rid: str,
    manifest: dict[str, Any],
    meta: dict[str, Any],
    expected_cell_ids: list[str],
    completeness: str,
) -> tuple[dict[tuple[str, str], dict[str, Any]], list[dict[str, Any]]]:
    """Load and validate one timed run's samples.csv and batches.json."""
    runs_dir = run_dir / "runs"
    cell_meta_map = _index_cell_meta(meta)

    csv_path = runs_dir / f"{rid}.samples.csv"
    samples = _load_samples_csv(csv_path, rid)
    if not samples and completeness == "complete":
        raise ValidationError(f"Run {rid} has zero samples while completeness='complete'")

    if completeness == "complete":
        present_cells = {cid for (cid, _mode) in samples.keys()}
        missing_cells = [cid for cid in expected_cell_ids if cid not in present_cells]
        if missing_cells:
            preview = ", ".join(missing_cells[:5])
            raise ValidationError(
                f"completeness='complete' violated in run {rid}: "
                f"{len(missing_cells)} missing CSV cells (e.g. {preview})"
            )

    run_cfg = meta.get("config") if isinstance(meta.get("config"), dict) else {}
    manifest_cfg = manifest.get("config") if isinstance(manifest.get("config"), dict) else {}

    # Verify CSV series counts and batch sizes match meta.json (and run config when present).
    for cid, cmeta in cell_meta_map.items():
        planned_mode = cmeta.get("measurement_mode")
        expected_n = cmeta.get("sample_count")
        expected_bs = cmeta.get("batch_size")
        if planned_mode in VALID_MODES:
            if (cid, planned_mode) not in samples:
                if completeness == "complete":
                    raise ValidationError(
                        f"completeness='complete' violated in run {rid}: "
                        f"missing primary CSV series ({planned_mode}) for {cid}"
                    )
            else:
                bucket = samples[(cid, planned_mode)]
                if expected_n is not None and len(bucket["vals"]) != int(expected_n):
                    raise ValidationError(
                        f"CSV observation count mismatch in {rid} for {cid} ({planned_mode}): "
                        f"CSV has {len(bucket['vals'])} rows, meta.json declares sample_count={expected_n}"
                    )
                if expected_bs is not None and bucket["batch_size"] != int(expected_bs):
                    raise ValidationError(
                        f"CSV batch_size mismatch in {rid} for {cid} ({planned_mode}): "
                        f"CSV has {bucket['batch_size']}, meta.json declares {expected_bs}"
                    )
                if completeness == "complete" and run_cfg:
                    cfg_expected: int | None = None
                    if planned_mode == "single_op":
                        is_sweep = (
                            cmeta.get("group") == "q2_sweep_grid"
                            or cid.startswith("q2_sweep_grid__")
                        )
                        if is_sweep and run_cfg.get("sweep_samples") is not None:
                            cfg_expected = int(run_cfg["sweep_samples"])
                        elif run_cfg.get("samples") is not None:
                            cfg_expected = int(run_cfg["samples"])
                    elif planned_mode == "batched_mean":
                        if run_cfg.get("batch_samples") is not None:
                            cfg_expected = int(run_cfg["batch_samples"])
                    elif planned_mode == "sustained":
                        if run_cfg.get("sustained_batches") is not None:
                            cfg_expected = int(run_cfg["sustained_batches"])
                    if cfg_expected is not None and len(bucket["vals"]) != cfg_expected:
                        raise ValidationError(
                            f"CSV observation count mismatch vs run config in {rid} for {cid} "
                            f"({planned_mode}): CSV has {len(bucket['vals'])} rows, config expects {cfg_expected}"
                        )

        comp_bs = cmeta.get("companion_batch_size")
        comp_n = cmeta.get("companion_sample_count")
        if comp_bs is not None or (comp_n is not None and int(comp_n) > 0):
            if (cid, "batched_mean") not in samples:
                raise ValidationError(
                    f"Missing companion batched_mean CSV series in {rid} for {cid} "
                    f"(meta.json declares companion_batch_size={comp_bs})"
                )
            cbucket = samples[(cid, "batched_mean")]
            if comp_bs is not None and cbucket["batch_size"] != int(comp_bs):
                raise ValidationError(
                    f"Companion CSV batch_size mismatch in {rid} for {cid}: "
                    f"CSV has {cbucket['batch_size']}, meta.json declares {comp_bs}"
                )
            if comp_n is not None and int(comp_n) > 0:
                if len(cbucket["vals"]) != int(comp_n):
                    raise ValidationError(
                        f"Companion CSV observation count mismatch in {rid} for {cid}: "
                        f"CSV has {len(cbucket['vals'])} rows, meta.json declares companion_sample_count={comp_n}"
                    )
            else:
                fallback_comp_n = run_cfg.get("batch_samples") or manifest_cfg.get("batch_samples")
                if fallback_comp_n is not None and len(cbucket["vals"]) != int(fallback_comp_n):
                    raise ValidationError(
                        f"Companion CSV observation count mismatch in {rid} for {cid}: "
                        f"CSV has {len(cbucket['vals'])} rows, config declares batch_samples={fallback_comp_n}"
                    )

    if manifest["run_kind"] == "full":
        for (_cid, mode), bucket in samples.items():
            if mode == "sustained" and min(bucket["vals"]) < 10**9:
                raise ValidationError(f"B1.3 sustained batch shorter than one second in {rid}")

    # Require and validate runs/<rid>.batches.json for every timed run.
    batches_path = runs_dir / f"{rid}.batches.json"
    batch_doc = _load_json(batches_path, f"{rid}.batches.json")
    _check_required_keys(
        batch_doc, ["schema_version", "run_id", "batches"], f"{rid}.batches.json"
    )
    if batch_doc["run_id"] != rid:
        raise ValidationError(
            f"Run ID mismatch in {batches_path}: got {batch_doc['run_id']!r}, expected {rid!r}"
        )
    _check_compat(manifest, batch_doc, f"{rid}.batches.json")
    batches_list = batch_doc["batches"]
    if not isinstance(batches_list, list):
        raise ValidationError(f"{rid}.batches.json batches must be a list")

    batch_counts_by_cell: dict[str, int] = defaultdict(int)
    for idx, rec in enumerate(batches_list):
        if not isinstance(rec, dict):
            raise ValidationError(f"Non-object batch record #{idx} in {batches_path}")
        _check_required_keys(
            rec,
            [
                "cell_id",
                "mode",
                "batch_idx",
                "ops",
                "digest_ok",
                "counts_ok",
                "expected_work_digest",
                "observed_work_digest",
            ],
            f"{rid}.batches.json[{idx}]",
        )
        bcid = rec["cell_id"]
        batch_counts_by_cell[bcid] += 1
        if completeness == "complete":
            if rec.get("digest_ok") is not True or rec.get("counts_ok") is not True:
                raise ValidationError(
                    f"completeness='complete' violated in {batches_path}: "
                    f"batch verification failed for {bcid} batch={rec.get('batch_idx')}"
                )
            exp_d = rec.get("expected_work_digest")
            obs_d = rec.get("observed_work_digest")
            if exp_d != obs_d:
                raise ValidationError(
                    f"completeness='complete' violated in {batches_path}: "
                    f"digest mismatch for {bcid}: observed {obs_d!r} != expected {exp_d!r}"
                )
            if exp_d not in (None, "0x0000000000000000") and obs_d in (
                None,
                "0x0000000000000000",
            ):
                raise ValidationError(
                    f"completeness='complete' violated in {batches_path}: "
                    f"zero observed digest for {bcid}"
                )

    for cid, cmeta in cell_meta_map.items():
        exp_total = cmeta.get("batch_verifications_total")
        exp_passed = cmeta.get("batch_verifications_passed")
        obs_total = batch_counts_by_cell.get(cid, 0)
        if exp_total is not None and obs_total != int(exp_total):
            raise ValidationError(
                f"Batch verification count mismatch in {rid} for {cid}: "
                f"batches.json has {obs_total} record(s), meta.json declares {exp_total}"
            )
        if completeness == "complete":
            if obs_total < 1:
                raise ValidationError(
                    f"completeness='complete' violated in {rid}: "
                    f"cell {cid} has zero batch verification records in {rid}.batches.json"
                )
            if exp_passed is not None and exp_total is not None and int(exp_passed) != int(exp_total):
                raise ValidationError(
                    f"completeness='complete' violated in {rid}: "
                    f"cell {cid} passed {exp_passed}/{exp_total} batch verifications"
                )

    return samples, batches_list


def load_and_validate_run_dir(run_dir: Path) -> dict[str, Any]:
    """Load and strictly validate all raw artifacts in a B1 run directory."""
    run_dir = Path(run_dir)
    meta_bundle = _load_run_dir_metadata(run_dir)
    manifest = meta_bundle["manifest"]
    run_metas = meta_bundle["run_metas"]
    expected_cell_ids = meta_bundle["expected_cell_ids"]
    completeness = meta_bundle["completeness"]

    run_samples: dict[str, dict[tuple[str, str], dict[str, Any]]] = {}
    run_batches: dict[str, list[dict[str, Any]]] = {}
    for rid in manifest["timed_run_ids"]:
        samples, batches = _load_and_validate_single_run(
            run_dir, rid, manifest, run_metas[rid], expected_cell_ids, completeness
        )
        run_samples[rid] = samples
        run_batches[rid] = batches

    return {
        "run_dir": str(run_dir),
        "manifest": manifest,
        "validation": meta_bundle["validation"],
        "allocations": meta_bundle["allocations"],
        "run_metas": run_metas,
        "run_samples": run_samples,
        "run_batches": run_batches,
        "expected_cell_ids": expected_cell_ids,
    }


def _index_cell_meta(meta: dict[str, Any]) -> dict[str, dict[str, Any]]:
    indexed: dict[str, dict[str, Any]] = {}
    for entry in meta.get("cells", []):
        cid = entry.get("cell_id")
        if cid:
            indexed[cid] = entry
    return indexed


def _build_decision_cards(
    cells: dict[str, dict[str, Any]],
    ranked_effects: list[dict[str, Any]],
    d080_matrix: list[dict[str, Any]],
    allocations: dict[str, Any],
) -> list[dict[str, Any]]:
    """Build the 6 honest, evidence-backed decision cards from measured data."""
    cards: list[dict[str, Any]] = []

    def _find_effects(prefix_or_group: str) -> list[dict[str, Any]]:
        return [e for e in ranked_effects if e["group"] == prefix_or_group and e["valid_runs"] > 0]

    def _best_effect(effects: list[dict[str, Any]]) -> dict[str, Any] | None:
        if not effects:
            return None
        return max(effects, key=lambda e: abs(e["median_delta"] or 0.0))

    def _verdict_for(effects: list[dict[str, Any]], res_limited_any: bool = False) -> str:
        if res_limited_any and not effects:
            return "Resolution-limited"
        if not effects:
            return "Weak / Inconclusive"
        top = _best_effect(effects)
        if top and top["direction_consistent"] and top["exceeds_run_spread"]:
            if abs(top["median_delta"] or 0.0) >= 20.0:
                return "Investigate"
            return "Monitor"
        return "Weak / Inconclusive"

    # Q1: Price storage
    q1_effects = _find_effects("q1_insert") + _find_effects("q1_match_state")
    q1_cells = [c for c in cells.values() if c["group"] in {"q1_insert", "q1_match_state"}]
    q1_res_lim = any(c["resolution_limited"] for c in q1_cells)
    q1_top = _best_effect(q1_effects)
    cards.append(
        {
            "id": "q1_price_storage",
            "question_num": "Q1",
            "title": "Should we investigate price storage?",
            "verdict": _verdict_for(q1_effects, q1_res_lim),
            "metric_summary": (
                f"{q1_top['label']}: {q1_top['median_delta']:+.1f} ns "
                f"[{q1_top['min_delta']:+.1f}, {q1_top['max_delta']:+.1f}]"
                if q1_top
                else "Insufficient resolved paired data"
            ),
            "evidence": (
                f"{len(q1_effects)} paired insert/match comparisons across P ∈ {{1,16,64,256}}"
                + (
                    f"; top effect {q1_top['label']} at {q1_top['boundary']} "
                    f"({q1_top['metric']}), direction_consistent={q1_top['direction_consistent']}, "
                    f"exceeds_spread={q1_top['exceeds_run_spread']}."
                    if q1_top
                    else "."
                )
            ),
            "confounder": (
                "std::map node allocation/free and std::deque chunking co-occur with tree "
                "rebalancing; P=1 match_last_order_removed forces N=1 (not N=512)."
            ),
            "next_experiment": (
                "Compare flat sorted-vector or B-tree price ladder against std::map on the "
                "identical P=64/256 insert_new vs insert_existing and match_last_order_removed traces."
            ),
        }
    )

    # Q2: Fills vs distinct prices
    q2_effects = _find_effects("q2_sweep_grid")
    q2_top = _best_effect(q2_effects)
    q2_cells = [c for c in cells.values() if c["group"] == "q2_sweep_grid"]
    q2_res_lim = any(c["resolution_limited"] for c in q2_cells)
    cards.append(
        {
            "id": "q2_fills_vs_prices",
            "question_num": "Q2",
            "title": "Fills (F) vs distinct prices (L)?",
            "verdict": _verdict_for(q2_effects, q2_res_lim),
            "metric_summary": (
                f"{q2_top['label']}: {q2_top['median_delta']:+.1f} ns "
                f"[{q2_top['min_delta']:+.1f}, {q2_top['max_delta']:+.1f}]"
                if q2_top
                else "Insufficient sweep comparisons"
            ),
            "evidence": (
                f"{len(q2_effects)} same-boundary sweep deltas holding F fixed while varying L "
                "(and vice versa) on P=128, N=1024."
                + (
                    f" Largest delta: {q2_top['median_delta']:+.1f} ns "
                    f"(exceeds_spread={q2_top['exceeds_run_spread']})."
                    if q2_top
                    else ""
                )
            ),
            "confounder": (
                "Varying L also changes per-level FIFO depth and depth-update event count D=L; "
                "Exchange adds event publication without altering Book matching."
            ),
            "next_experiment": (
                "Run B1.3 full 100,000-sample sweeps for F=64 across L ∈ {1,4,16,64} on a quiet "
                "Linux host with hardware cache/branch counters to isolate level-erase vs FIFO cost."
            ),
        }
    )

    # Q3: Reusable buffers
    q3_effects = _find_effects("q3_buffers")
    q3_top = _best_effect(q3_effects)
    q3_cells = [c for c in cells.values() if c["group"] == "q3_buffers"]
    q3_res_lim = any(c["resolution_limited"] for c in q3_cells)
    cards.append(
        {
            "id": "q3_reusable_buffers",
            "question_num": "Q3",
            "title": "Should we study reusable buffers?",
            "verdict": _verdict_for(q3_effects, q3_res_lim),
            "metric_summary": (
                f"{q3_top['label']}: {q3_top['median_delta']:+.1f} ns "
                f"[{q3_top['min_delta']:+.1f}, {q3_top['max_delta']:+.1f}]"
                if q3_top
                else "Insufficient buffer comparisons"
            ),
            "evidence": (
                f"Paired exact vs residual, prior_h0 vs prior_h64 (equal cap=64), and "
                f"growing vs warmed ({len(q3_effects)} paired effects measured)."
            ),
            "confounder": (
                "Private Exchange/RecordingEventSink capacities and bucket counts are unknown; "
                "multi-instance growing fixtures touch more cache lines than a single hot instance."
            ),
            "next_experiment": (
                "Measure growing vs warmed with 100,000 samples at F=64, L=16 and inspect "
                "p99/p99.9 reallocation spikes plus allocation bytes per op in gojupa_b1_alloc."
            ),
        }
    )

    # Q4: Owner routing
    q4_effects = _find_effects("q4_routing")
    q4_top = _best_effect(q4_effects)
    q4_cells = [c for c in cells.values() if c["group"] == "q4_routing"]
    q4_res_lim = any(c["resolution_limited"] for c in q4_cells)
    cards.append(
        {
            "id": "q4_owner_routing",
            "question_num": "Q4",
            "title": "Is owner routing worth profiling?",
            "verdict": _verdict_for(q4_effects, q4_res_lim),
            "metric_summary": (
                f"{q4_top['label']}: {q4_top['median_delta']:+.1f} ns "
                f"[{q4_top['min_delta']:+.1f}, {q4_top['max_delta']:+.1f}]"
                if q4_top
                else "Insufficient routing comparisons"
            ),
            "evidence": (
                f"Remote resting orders varied across {{0, 1024, 65536}} on InstrumentId{{2}} "
                f"with identical local book seed on InstrumentId{{1}} "
                f"({len(q4_effects)} paired effects)."
            ),
            "confounder": (
                "Cache footprint confounder: 65,536 remote orders expand resident memory and "
                "L1/L2/L3 pressure alongside hash-table load factor. OrderId history advances "
                "deterministically on routing_sweep_residual."
            ),
            "next_experiment": (
                "Profile LLC misses and hash-probe instructions with perf/Instruments comparing "
                "remote=0 vs remote=65536 before attributing delta solely to unordered_map hashing."
            ),
        }
    )

    # Q5: Observation overhead
    q5_effects = _find_effects("q5_observation")
    q5_cells = [c for c in cells.values() if c["group"] == "q5_observation"]
    q5_top = _best_effect(q5_effects)
    q5_res_lim = any(c["resolution_limited"] for c in q5_cells)
    cards.append(
        {
            "id": "q5_observation_overhead",
            "question_num": "Q5",
            "title": "Can diagnostics distort a run?",
            "verdict": _verdict_for(q5_effects, q5_res_lim),
            "metric_summary": (
                f"{q5_top['label']}: {q5_top['median_delta']:+.1f} ns "
                f"[{q5_top['min_delta']:+.1f}, {q5_top['max_delta']:+.1f}]"
                if q5_top
                else "Observation measured separately from submissions"
            ),
            "evidence": (
                f"Snapshot create/destroy measured across N ∈ {{64,512,4096}} at P=64 and "
                f"recorder_clear measured standalone ({len(q5_cells)} cells); kept outside "
                "single-order submission timers."
            ),
            "confounder": (
                "Snapshot destroy cost depends on allocator free-list state; recorder_clear "
                "may be sub-resolution and uses batched_mean without per-op tails."
            ),
            "next_experiment": (
                "Verify snapshot create bytes scale linearly with N * sizeof(Order) and confirm "
                "no diagnostic calls enter hot-path submission loops."
            ),
        }
    )

    # Q6: D080 allocation freedom
    controls_ok = all(bool(c.get("passed")) for c in allocations.get("controls", []))
    d080_ok = bool(allocations.get("d080_passed")) and controls_ok
    d080_checked = len(d080_matrix)
    d080_zero = sum(1 for row in d080_matrix if row.get("passed"))
    if not controls_ok:
        d080_verdict = "Invalid (control failed)"
    elif d080_ok and d080_checked > 0 and d080_zero == d080_checked:
        d080_verdict = "No issue (D080 passed)"
    else:
        d080_verdict = "Investigate (violation)"
    cards.append(
        {
            "id": "q6_d080_allocations",
            "question_num": "Q6",
            "title": "Does D080 hold on this build?",
            "verdict": d080_verdict,
            "metric_summary": f"{d080_zero}/{d080_checked} ladder read & match cells at 0 allocs/op",
            "evidence": (
                f"Separate instrumented binary (gojupa_b1_alloc): controls_ok={controls_ok}, "
                f"d080_passed={allocations.get('d080_passed')}, "
                f"violations={len(allocations.get('d080_violations', []))}. "
                "Frees on exhausted levels are reported separately."
            ),
            "confounder": (
                "Covers C++ global operator new/new[]/delete/delete[] only; direct "
                "malloc/mmap/page faults are unobserved."
            ),
            "next_experiment": (
                "Investigate any non-zero alloc_calls immediately before publishing; re-run "
                "gojupa_b1_alloc after any PriceLadder container change."
            ),
        }
    )
    return cards


def _lookup_cell(
    cells: dict[str, dict[str, Any]],
    group: str,
    boundary: str,
    variant: str,
    side: str,
    **param_match: int | str,
) -> dict[str, Any] | None:
    for c in cells.values():
        if (
            c["group"] == group
            and c["boundary"] == boundary
            and c["variant"] == variant
            and c["side"] == side
        ):
            params = c["params"]
            if all(params.get(k) == v for k, v in param_match.items()):
                return c
    return None


def _build_paired_effects(cells: dict[str, dict[str, Any]]) -> list[dict[str, Any]]:
    """Build curated same-boundary paired comparisons answering Q1–Q5."""
    effects: list[dict[str, Any]] = []

    def _add(
        a: dict[str, Any] | None,
        b: dict[str, Any] | None,
        label: str,
        group: str,
        metric: str = "p50",
        confounder: str = "",
        next_experiment: str = "",
    ) -> None:
        if a is None or b is None:
            return
        if a["boundary"] != b["boundary"]:
            return
        eff = compute_paired_delta(
            a,
            b,
            metric=metric,
            label=label,
            group=group,
            confounder=confounder,
            next_experiment=next_experiment,
        )
        if eff["valid_runs"] > 0:
            effects.append(eff)

    # Q1: insert_new vs insert_existing at P=64,256 across boundaries & sides.
    for boundary in ("ladder", "book", "exchange"):
        for p in (1, 16, 64, 256):
            for side in ("buy", "sell"):
                a = _lookup_cell(cells, "q1_insert", boundary, "insert_existing_level", side, P=p)
                b = _lookup_cell(cells, "q1_insert", boundary, "insert_new_level", side, P=p)
                _add(
                    a,
                    b,
                    f"{boundary} insert new−existing (P={p}, {side})",
                    "q1_insert",
                    confounder="Node allocation and tree rebalance occur on new level.",
                    next_experiment=f"Profile map node alloc vs lookup at P={p}.",
                )
        for p in (64, 256):
            for side in ("buy", "sell"):
                part = _lookup_cell(cells, "q1_match_state", boundary, "match_partial", side, P=p)
                succ = _lookup_cell(
                    cells, "q1_match_state", boundary, "match_full_with_successor", side, P=p
                )
                last = _lookup_cell(
                    cells, "q1_match_state", boundary, "match_last_order_removed", side, P=p
                )
                _add(
                    part,
                    succ,
                    f"{boundary} match successor−partial (P={p}, {side})",
                    "q1_match_state",
                    confounder="FIFO pop may free a deque chunk.",
                    next_experiment="Compare deque vs intrusive list FIFO pop cost.",
                )
                _add(
                    succ,
                    last,
                    f"{boundary} match last−successor (P={p}, {side})",
                    "q1_match_state",
                    confounder="Level erase releases std::map node.",
                    next_experiment="Isolate map node erase cost with pooled nodes.",
                )

    # Q2: Fills vs distinct prices (sweep grid) at same boundary.
    for boundary in ("book", "exchange"):
        for side in ("buy", "sell"):
            for f in (4, 16, 64):
                a = _lookup_cell(cells, "q2_sweep_grid", boundary, "exact", side, F=f, L=1)
                b = _lookup_cell(cells, "q2_sweep_grid", boundary, "exact", side, F=f, L=f)
                _add(
                    a,
                    b,
                    f"{boundary} sweep F={f} L={f}−L=1 ({side}, exact)",
                    "q2_sweep_grid",
                    confounder="Depth update events scale with D=L alongside level erases.",
                    next_experiment=f"Measure F={f} with hardware branch/cache counters across L.",
                )
            for l_val in (1, 4):
                a = _lookup_cell(cells, "q2_sweep_grid", boundary, "exact", side, F=l_val, L=l_val)
                b = _lookup_cell(cells, "q2_sweep_grid", boundary, "exact", side, F=64, L=l_val)
                _add(
                    a,
                    b,
                    f"{boundary} sweep L={l_val} F=64−F={l_val} ({side}, exact)",
                    "q2_sweep_grid",
                    confounder="Execution count scales both matching loop and event writes.",
                    next_experiment="Isolate fill loop vs event append cost on fixed L.",
                )
            # Q3a: residual vs exact at F=1,16,64.
            for f, l_val in ((1, 1), (16, 4), (64, 16)):
                a = _lookup_cell(cells, "q2_sweep_grid", boundary, "exact", side, F=f, L=l_val)
                b = _lookup_cell(cells, "q2_sweep_grid", boundary, "residual", side, F=f, L=l_val)
                _add(
                    a,
                    b,
                    f"{boundary} residual−exact (F={f}, L={l_val}, {side})",
                    "q3_buffers",
                    confounder="Residual adds one same-side insert and one extra depth update.",
                    next_experiment="Separate resting insert cost from extra depth event write.",
                )

    # Q3b/c: prior_h64 vs prior_h0, growing vs warmed.
    for side in ("buy", "sell"):
        a = _lookup_cell(cells, "q3_buffers", "book", "prior_h0", side)
        b = _lookup_cell(cells, "q3_buffers", "book", "prior_h64", side)
        _add(
            a,
            b,
            f"book prior_h64−prior_h0 (cap=64, {side})",
            "q3_buffers",
            confounder="Equal reserved capacity; isolates clear() work only.",
            next_experiment="Test larger H=1024 if Execution becomes non-trivially destructible.",
        )
        for boundary in ("book", "exchange"):
            w = _lookup_cell(cells, "q3_buffers", boundary, "warmed", side)
            g = _lookup_cell(cells, "q3_buffers", boundary, "growing", side)
            _add(
                w,
                g,
                f"{boundary} growing−warmed (F=64, L=16, {side})",
                "q3_buffers",
                confounder="Multi-instance cold fixture batch touches more cache lines.",
                next_experiment="Compare p99/p99.9 tails at 100k samples for reallocation spikes.",
            )

    # Q4: routing remote=1024, 65536 vs remote=0.
    for variant in ("routing_partial_hit", "routing_sweep_residual"):
        for side in ("buy", "sell"):
            r0 = _lookup_cell(cells, "q4_routing", "exchange", variant, side, remote=0)
            for remote in (1024, 65536):
                rn = _lookup_cell(cells, "q4_routing", "exchange", variant, side, remote=remote)
                _add(
                    r0,
                    rn,
                    f"routing {variant} remote={remote}−0 ({side})",
                    "q4_routing",
                    confounder=(
                        "Resident memory & cache footprint expand with remote orders; "
                        "OrderId history advances on routing_sweep_residual."
                    ),
                    next_experiment="Capture L1/LLC miss profile before changing hash container.",
                )

    # Q5: snapshot create scaling N=4096 vs N=64.
    for variant in (
        "book_snapshot_create",
        "book_snapshot_destroy",
        "exchange_snapshot_create",
        "exchange_snapshot_destroy",
    ):
        for side in ("buy", "sell"):
            c_small = _lookup_cell(cells, "q5_observation", "observation", variant, side, N=64)
            c_large = _lookup_cell(cells, "q5_observation", "observation", variant, side, N=4096)
            if c_small is None or c_large is None:
                b_guess = "book" if variant.startswith("book_") else "exchange"
                c_small = _lookup_cell(cells, "q5_observation", b_guess, variant, side, N=64)
                c_large = _lookup_cell(cells, "q5_observation", b_guess, variant, side, N=4096)
            _add(
                c_small,
                c_large,
                f"observation {variant} N=4096−N=64 ({side})",
                "q5_observation",
                confounder="Linear copy/free traversal at P=64; kept outside submission timing.",
                next_experiment="Confirm bytes/op scales linearly with N * sizeof(Order).",
            )

    effects.sort(key=lambda e: abs(e["median_delta"] or 0.0), reverse=True)
    return effects


def build_b13_resumable_commands(
    *,
    out_dir: str = "artifacts/b1-3",
    seed: int = 42,
    runs: int = 5,
    sweep_samples: int = 100_000,
    samples: int = 10_000,
    batch_samples: int = 500,
    warmup: int = 1000,
    sustained_seconds: float = 1.0,
    sustained_batches: int = 5,
) -> list[str]:
    """Build the canonical, resumable B1.3 full-campaign command sequence."""
    run_ids = [f"b13-r{i}" for i in range(1, runs + 1)]
    commands = [
        f"python3 benchmarks/run_b1.py validate --seed {seed} --out-dir {out_dir}",
        f"python3 benchmarks/run_b1.py run-alloc --seed {seed} --out-dir {out_dir}",
    ]
    for i, rid in enumerate(run_ids, start=1):
        commands.append(
            f"python3 benchmarks/run_b1.py run-timed --run-id {rid} --run-index {i} "
            f"--seed {seed} --samples {samples} --sweep-samples {sweep_samples} "
            f"--batch-samples {batch_samples} --warmup {warmup} "
            f"--sustained-seconds {sustained_seconds} --sustained-batches {sustained_batches} "
            f"--out-dir {out_dir}"
        )
    expected_ids = ",".join(run_ids)
    commands.append(
        f"python3 benchmarks/run_b1.py write-manifest --run-dir {out_dir} "
        f"--run-kind full --seed {seed} --expected-run-ids {expected_ids}"
    )
    commands.append(
        f"python3 benchmarks/run_b1.py report --run-dir {out_dir} --out-dir {out_dir}"
    )
    return commands


def _estimate_b13_cost(
    cells: dict[str, dict[str, Any]],
    run_metas: dict[str, dict[str, Any]],
    manifest: dict[str, Any],
) -> dict[str, Any]:
    """Extrapolate full B1.3 campaign wall-clock time, sample count, and CSV size from pilot.

    Classifies every cell by its planned C++ `measurement_mode` (never `effective_mode`) and
    separately accounts for primary observations, companion `batched_mean` fallback batches,
    warmup, and fixed per-run overhead (`duration_sec - sum(cell_wall_sec)`).
    """
    pilot_durations = [
        float(m.get("duration_sec", 0.0)) for m in run_metas.values() if m.get("duration_sec")
    ]
    avg_pilot_run_sec = statistics.mean(pilot_durations) if pilot_durations else 0.0

    b13_runs = 5
    b13_sweep_samples = 100_000
    b13_other_single_samples = 10_000
    b13_batched_batches = 500
    b13_warmup = 1000
    b13_sustained_batches = 5
    b13_sustained_sec = 1.0

    sweep_cells = 0
    other_single_cells = 0
    native_batched_cells = 0
    sustained_cells = 0
    companion_cells = 0
    companion_sweep_cells = 0
    companion_other_single_cells = 0
    pilot_samples_total = 0

    sweep_primary_sec = 0.0
    sweep_pilot_n = 0
    other_primary_sec = 0.0
    other_pilot_n = 0
    batched_primary_sec = 0.0
    batched_pilot_n = 0
    companion_sec_total = 0.0
    companion_pilot_n = 0

    est_warmup_per_run = 0.0
    est_primary_per_run = 0.0
    est_companion_per_run = 0.0
    used_split_timings = False
    used_cell_wall_sec = False

    meta_by_run_cell = {rid: _index_cell_meta(meta) for rid, meta in run_metas.items()}

    # Fixed per-run overhead: pre-cell oracle validation, clock calibration, canaries, serialization.
    run_overheads: list[float] = []
    for rid, meta in run_metas.items():
        dur = meta.get("duration_sec")
        c_walls = [
            float(c["cell_wall_sec"])
            for c in meta.get("cells", [])
            if isinstance(c.get("cell_wall_sec"), (int, float))
        ]
        if isinstance(dur, (int, float)) and dur > 0 and c_walls:
            run_overheads.append(max(0.0, float(dur) - sum(c_walls)))
    avg_run_overhead_sec = statistics.mean(run_overheads) if run_overheads else 0.0

    pilot_cfg = manifest.get("config", {})
    pilot_sustained_sec_cfg = float(pilot_cfg.get("sustained_seconds", 0.5)) * int(
        pilot_cfg.get("sustained_batches", 3)
    )
    pilot_warmup_cfg = int(pilot_cfg.get("warmup", 1000))

    for cid, cell in cells.items():
        if cell.get("missing"):
            continue
        planned_mode: str | None = None
        for rid in cell["per_run"]:
            pm = meta_by_run_cell.get(rid, {}).get(cid, {}).get("measurement_mode")
            if pm in VALID_MODES:
                planned_mode = str(pm)
                break
        if planned_mode is None:
            modes_present = {
                m for rinfo in cell["per_run"].values() for m in rinfo.get("modes", [])
            }
            if "sustained" in modes_present:
                planned_mode = "sustained"
            elif "single_op" in modes_present:
                planned_mode = "single_op"
            else:
                planned_mode = "batched_mean"

        is_sustained = planned_mode == "sustained"
        is_sweep = (
            planned_mode == "single_op"
            and cell["group"] == "q2_sweep_grid"
            and cell["boundary"] in {"book", "exchange"}
        )
        is_other_single = planned_mode == "single_op" and not is_sweep
        is_native_batched = planned_mode == "batched_mean"
        has_companion = planned_mode == "single_op" and any(
            rinfo.get("batch_mean") is not None for rinfo in cell["per_run"].values()
        )

        if is_sustained:
            sustained_cells += 1
        elif is_sweep:
            sweep_cells += 1
        elif is_other_single:
            other_single_cells += 1
        else:
            native_batched_cells += 1

        if has_companion:
            companion_cells += 1
            if is_sweep:
                companion_sweep_cells += 1
            else:
                companion_other_single_cells += 1

        per_run_warmups: list[float] = []
        per_run_primaries: list[float] = []
        per_run_companions: list[float] = []

        for rid, rinfo in cell["per_run"].items():
            n_single = int(rinfo["percentiles"]["n"] or 0)
            n_batch = int(rinfo["batch_mean"]["batch_count"]) if rinfo.get("batch_mean") else 0
            n_sust = int(rinfo["sustained"]["batch_count"]) if rinfo.get("sustained") else 0
            pilot_samples_total += n_single + n_batch + n_sust

            cmeta = meta_by_run_cell.get(rid, {}).get(cid, {})
            run_cfg = run_metas.get(rid, {}).get("config", {})
            run_warmup = int(run_cfg.get("warmup") or pilot_warmup_cfg or 1000)

            has_split = all(
                isinstance(cmeta.get(k), (int, float))
                for k in ("warmup_wall_sec", "primary_wall_sec", "companion_wall_sec")
            )
            if has_split:
                used_split_timings = True
                used_cell_wall_sec = True
                w_sec = max(0.0, float(cmeta["warmup_wall_sec"]))
                p_sec = max(0.0, float(cmeta["primary_wall_sec"]))
                c_sec = max(0.0, float(cmeta["companion_wall_sec"]))

                w_scale = (
                    (b13_warmup / run_warmup)
                    if (planned_mode == "single_op" and run_warmup > 0)
                    else 1.0
                )
                per_run_warmups.append(w_sec * w_scale)

                if is_sustained:
                    run_sust_target = float(
                        run_cfg.get("sustained_seconds", pilot_cfg.get("sustained_seconds", 0.5))
                    ) * int(run_cfg.get("sustained_batches", pilot_cfg.get("sustained_batches", 3)))
                    s_scale = (
                        (b13_sustained_batches * b13_sustained_sec) / run_sust_target
                        if run_sust_target > 0
                        else 1.0
                    )
                    per_run_primaries.append(p_sec * s_scale)
                elif is_sweep and n_single > 0:
                    sweep_primary_sec += p_sec
                    sweep_pilot_n += n_single
                    per_run_primaries.append(p_sec * (b13_sweep_samples / n_single))
                elif is_other_single and n_single > 0:
                    other_primary_sec += p_sec
                    other_pilot_n += n_single
                    per_run_primaries.append(p_sec * (b13_other_single_samples / n_single))
                elif is_native_batched and n_batch > 0:
                    batched_primary_sec += p_sec
                    batched_pilot_n += n_batch
                    per_run_primaries.append(p_sec * (b13_batched_batches / n_batch))

                if has_companion and n_batch > 0:
                    companion_sec_total += c_sec
                    companion_pilot_n += n_batch
                    per_run_companions.append(c_sec * (b13_batched_batches / n_batch))
            else:
                wall = cmeta.get("cell_wall_sec")
                if isinstance(wall, (int, float)) and wall > 0:
                    used_cell_wall_sec = True
                    wall_f = float(wall)
                    if is_sustained:
                        s_scale = (
                            (b13_sustained_batches * b13_sustained_sec) / pilot_sustained_sec_cfg
                            if pilot_sustained_sec_cfg > 0
                            else 1.0
                        )
                        per_run_primaries.append(wall_f * s_scale)
                    elif is_sweep and n_single > 0:
                        sweep_primary_sec += wall_f
                        sweep_pilot_n += n_single
                        p_scale = b13_sweep_samples / n_single
                        c_scale = (b13_batched_batches / n_batch) if (has_companion and n_batch > 0) else 0.0
                        per_run_primaries.append(wall_f * max(p_scale, c_scale))
                    elif is_other_single and n_single > 0:
                        other_primary_sec += wall_f
                        other_pilot_n += n_single
                        p_scale = b13_other_single_samples / n_single
                        c_scale = (b13_batched_batches / n_batch) if (has_companion and n_batch > 0) else 0.0
                        per_run_primaries.append(wall_f * max(p_scale, c_scale))
                    elif is_native_batched and n_batch > 0:
                        batched_primary_sec += wall_f
                        batched_pilot_n += n_batch
                        per_run_primaries.append(wall_f * (b13_batched_batches / n_batch))

        if per_run_warmups:
            est_warmup_per_run += statistics.mean(per_run_warmups)
        if per_run_primaries:
            est_primary_per_run += statistics.mean(per_run_primaries)
        if per_run_companions:
            est_companion_per_run += statistics.mean(per_run_companions)

    n_pilot_runs = max(1, len(run_metas))
    pilot_samples_per_run = max(1, pilot_samples_total // n_pilot_runs)
    non_sustained_run_sec = max(0.0, avg_pilot_run_sec - pilot_sustained_sec_cfg)
    global_sec_per_sample = (
        non_sustained_run_sec / pilot_samples_per_run if non_sustained_run_sec > 0 else 0.0005
    )
    sweep_sec_per_sample = (
        (sweep_primary_sec / sweep_pilot_n) if sweep_pilot_n > 0 else global_sec_per_sample
    )
    other_sec_per_sample = (
        (other_primary_sec / other_pilot_n) if other_pilot_n > 0 else global_sec_per_sample
    )
    batched_sec_per_batch = (
        (batched_primary_sec / batched_pilot_n) if batched_pilot_n > 0 else global_sec_per_sample
    )
    companion_sec_per_batch = (
        (companion_sec_total / companion_pilot_n) if companion_pilot_n > 0 else 0.0
    )

    b13_primary_samples_per_run = (
        sweep_cells * b13_sweep_samples
        + other_single_cells * b13_other_single_samples
        + native_batched_cells * b13_batched_batches
        + sustained_cells * b13_sustained_batches
    )
    b13_companion_samples_per_run = companion_cells * b13_batched_batches
    b13_samples_per_run = b13_primary_samples_per_run + b13_companion_samples_per_run
    b13_total_samples = b13_runs * b13_samples_per_run
    b13_primary_only_total_samples = b13_runs * b13_primary_samples_per_run

    if used_cell_wall_sec:
        est_primary_only_run_sec = avg_run_overhead_sec + est_warmup_per_run + est_primary_per_run
        est_run_sec = est_primary_only_run_sec + est_companion_per_run
    else:
        est_sustained_per_run = sustained_cells * b13_sustained_batches * b13_sustained_sec
        est_primary_only_run_sec = (
            sweep_cells * b13_sweep_samples * sweep_sec_per_sample
            + other_single_cells * b13_other_single_samples * other_sec_per_sample
            + native_batched_cells * b13_batched_batches * batched_sec_per_batch
            + est_sustained_per_run
        )
        est_companion_per_run = companion_cells * b13_batched_batches * global_sec_per_sample
        est_run_sec = est_primary_only_run_sec + est_companion_per_run

    est_total_sec = est_run_sec * b13_runs + 15.0
    est_primary_only_total_sec = est_primary_only_run_sec * b13_runs + 15.0

    bytes_per_row = 68.0
    csv_total_bytes = 0
    for rdir_str in [manifest.get("_run_dir", "")]:
        if rdir_str:
            runs_dir = Path(rdir_str) / "runs"
            for rid in run_metas:
                csv_p = runs_dir / f"{rid}.samples.csv"
                if csv_p.is_file():
                    csv_total_bytes += csv_p.stat().st_size
    if csv_total_bytes > 0 and pilot_samples_total > 0:
        bytes_per_row = csv_total_bytes / pilot_samples_total
    est_csv_mb = (b13_total_samples * bytes_per_row) / (1024 * 1024)
    est_primary_only_csv_mb = (b13_primary_only_total_samples * bytes_per_row) / (1024 * 1024)

    commands = build_b13_resumable_commands(
        out_dir="artifacts/b1-3",
        seed=int(manifest.get("seed", 42)),
        runs=b13_runs,
        sweep_samples=b13_sweep_samples,
        samples=b13_other_single_samples,
        batch_samples=b13_batched_batches,
        warmup=b13_warmup,
        sustained_seconds=b13_sustained_sec,
        sustained_batches=b13_sustained_batches,
    )

    return {
        "pilot_avg_run_sec": round(avg_pilot_run_sec, 2),
        "pilot_samples_per_run": pilot_samples_per_run,
        "empirical_ms_per_sample": round(global_sec_per_sample * 1000.0, 5),
        "empirical_sweep_ms_per_sample": round(sweep_sec_per_sample * 1000.0, 5),
        "empirical_other_ms_per_sample": round(other_sec_per_sample * 1000.0, 5),
        "empirical_batched_ms_per_batch": round(batched_sec_per_batch * 1000.0, 5),
        "empirical_companion_ms_per_batch": round(companion_sec_per_batch * 1000.0, 5),
        "weighted_by_cell_wall_sec": used_cell_wall_sec,
        "split_phase_timings": used_split_timings,
        "empirical_bytes_per_csv_row": round(bytes_per_row, 1),
        "b13_runs": b13_runs,
        "b13_sweep_cells": sweep_cells,
        "b13_other_single_cells": other_single_cells,
        "b13_batched_cells": native_batched_cells,
        "b13_sustained_cells": sustained_cells,
        "b13_companion_cells": companion_cells,
        "b13_companion_sweep_cells": companion_sweep_cells,
        "b13_companion_other_single_cells": companion_other_single_cells,
        "b13_primary_samples_per_run": b13_primary_samples_per_run,
        "b13_companion_samples_per_run": b13_companion_samples_per_run,
        "b13_samples_per_run": b13_samples_per_run,
        "b13_total_samples": b13_total_samples,
        "b13_primary_only_total_samples": b13_primary_only_total_samples,
        "estimated_run_overhead_sec": round(avg_run_overhead_sec, 2),
        "estimated_warmup_sec_per_run": round(est_warmup_per_run, 2),
        "estimated_primary_sec_per_run": round(est_primary_per_run, 2),
        "estimated_companion_sec_per_run": round(est_companion_per_run, 2),
        "estimated_run_minutes": round(est_run_sec / 60.0, 2),
        "estimated_total_minutes": round(est_total_sec / 60.0, 2),
        "estimated_primary_only_run_minutes": round(est_primary_only_run_sec / 60.0, 2),
        "estimated_primary_only_total_minutes": round(est_primary_only_total_sec / 60.0, 2),
        "estimated_raw_csv_mb": round(est_csv_mb, 1),
        "estimated_primary_only_raw_csv_mb": round(est_primary_only_csv_mb, 1),
        "resumable_commands": commands,
    }


def _index_alloc_records(allocations: dict[str, Any]) -> dict[str, dict[str, dict[str, Any]]]:
    """Index allocation records by cell_id -> mode so steady traces never overwrite single_op."""
    indexed: dict[str, dict[str, dict[str, Any]]] = defaultdict(dict)
    for row in allocations.get("cells", []):
        cid = row.get("cell_id")
        mode = str(row.get("mode", "single_op"))
        if cid:
            indexed[cid][mode] = row
    return indexed


def _build_d080_matrix(
    validation: dict[str, Any], allocations: dict[str, Any]
) -> list[dict[str, Any]]:
    alloc_by_cell_mode = _index_alloc_records(allocations)
    all_ids = sorted(
        set(c["cell_id"] for c in validation.get("cells", []) if "cell_id" in c)
        | set(alloc_by_cell_mode.keys())
    )
    matrix: list[dict[str, Any]] = []
    for cid in all_ids:
        parsed = parse_cell_id(cid)
        if not is_d080_cell(parsed):
            continue
        modes_map = alloc_by_cell_mode.get(cid, {})
        single_row = modes_map.get("single_op")
        steady_row = modes_map.get("d080_steady_trace")
        if single_row is None:
            single_row = next(iter(modes_map.values()), None)
        if single_row is None:
            matrix.append(
                {
                    "cell_id": cid,
                    "group": parsed["group"],
                    "variant": parsed["variant"],
                    "side": parsed["side"],
                    "params_raw": parsed["params_raw"],
                    "alloc_calls_per_op": None,
                    "requested_bytes_per_op": None,
                    "free_calls_per_op": None,
                    "steady_trace": None,
                    "passed": False,
                    "status": "missing",
                }
            )
            continue
        alloc_calls = single_row.get("alloc_calls_per_op", None)
        single_pass = alloc_calls == 0
        steady_payload = None
        steady_pass = True
        if steady_row is not None:
            st_alloc = steady_row.get("alloc_calls_per_op", None)
            steady_pass = st_alloc == 0
            steady_payload = {
                "ops": steady_row.get("ops", 1),
                "alloc_calls_per_op": st_alloc,
                "requested_bytes_per_op": steady_row.get("requested_bytes_per_op", 0),
                "free_calls_per_op": steady_row.get("free_calls_per_op", 0),
                "passed": steady_pass,
            }
        passed = single_pass and steady_pass
        matrix.append(
            {
                "cell_id": cid,
                "group": parsed["group"],
                "variant": parsed["variant"],
                "side": parsed["side"],
                "params_raw": parsed["params_raw"],
                "ops": single_row.get("ops", 1),
                "alloc_calls_per_op": alloc_calls,
                "requested_bytes_per_op": single_row.get("requested_bytes_per_op", 0),
                "free_calls_per_op": single_row.get("free_calls_per_op", 0),
                "array_alloc_calls_per_op": single_row.get("array_alloc_calls_per_op", 0),
                "aligned_alloc_calls_per_op": single_row.get("aligned_alloc_calls_per_op", 0),
                "sized_delete_calls_per_op": single_row.get("sized_delete_calls_per_op", 0),
                "steady_trace": steady_payload,
                "passed": passed,
                "status": "pass" if passed else "fail",
            }
        )
    return matrix


def build_summary(run_dir: Path) -> dict[str, Any]:
    """Load raw artifacts streaming one run at a time, verify contract, and compute summary JSON."""
    run_dir = Path(run_dir)
    loaded = _load_run_dir_metadata(run_dir)
    manifest = dict(loaded["manifest"])
    manifest["_run_dir"] = str(run_dir)
    validation = loaded["validation"]
    allocations = loaded["allocations"]
    run_metas = loaded["run_metas"]
    expected_cell_ids = loaded["expected_cell_ids"]
    completeness = loaded["completeness"]
    timed_run_ids = manifest["timed_run_ids"]

    val_by_cell = {c["cell_id"]: c for c in validation.get("cells", []) if "cell_id" in c}
    alloc_by_cell_mode = _index_alloc_records(allocations)
    meta_by_run_cell = {rid: _index_cell_meta(meta) for rid, meta in run_metas.items()}

    # Stream one run at a time to keep peak memory bounded (<200 MiB on 46M+ row B1.3 runs).
    per_cell_runs: dict[str, dict[str, dict[str, Any]]] = defaultdict(dict)
    per_cell_modes: dict[str, set[str]] = defaultdict(set)
    observed_cell_ids: set[str] = set()
    parsed_cache: dict[str, tuple[dict[str, Any], bool]] = {}

    for rid in timed_run_ids:
        samples_map, _batches = _load_and_validate_single_run(
            run_dir, rid, manifest, run_metas[rid], expected_cell_ids, completeness
        )
        run_cids = {cid for (cid, _mode) in samples_map.keys()}
        observed_cell_ids.update(run_cids)

        for cid in sorted(run_cids):
            if cid not in parsed_cache:
                p = parse_cell_id(cid)
                parsed_cache[cid] = (p, is_key_decision_cell(p))
            _parsed, key_cell = parsed_cache[cid]
            cmeta = meta_by_run_cell[rid].get(cid, {})
            has_single = (cid, "single_op") in samples_map
            has_batched = (cid, "batched_mean") in samples_map
            has_sustained = (cid, "sustained") in samples_map

            r_entry: dict[str, Any] = {
                "modes": [],
                "percentiles": {
                    "n": 0,
                    "raw_min": None,
                    "raw_max": None,
                    "mean": None,
                    "p50": None,
                    "p95": None,
                    "p99": None,
                    "p99_9": None,
                    "suppressed": {},
                },
                "zero_tick_fraction": 0.0,
                "batch_mean": None,
                "sustained": None,
                "ccdf": None,
                "time_order": None,
            }
            if cmeta.get("warmup_first_half_median_ns") is not None:
                r_entry["warmup_first_half_median_ns"] = cmeta["warmup_first_half_median_ns"]
            if cmeta.get("warmup_second_half_median_ns") is not None:
                r_entry["warmup_second_half_median_ns"] = cmeta["warmup_second_half_median_ns"]
            if cmeta.get("batch_verifications_passed") is not None:
                r_entry["batch_verifications_passed"] = cmeta["batch_verifications_passed"]
            if cmeta.get("batch_verifications_total") is not None:
                r_entry["batch_verifications_total"] = cmeta["batch_verifications_total"]
            if cmeta.get("estimated_peak_batch_bytes"):
                r_entry["estimated_peak_batch_bytes"] = cmeta["estimated_peak_batch_bytes"]
            if cmeta.get("observable_capacity_before") not in (None, "unknown"):
                r_entry["observable_capacity_before"] = cmeta["observable_capacity_before"]
            if cmeta.get("observable_capacity_after") not in (None, "unknown"):
                r_entry["observable_capacity_after"] = cmeta["observable_capacity_after"]
            if cmeta.get("private_capacity_status") not in (None, "unknown"):
                r_entry["private_capacity_status"] = cmeta["private_capacity_status"]
            if cmeta.get("execution_order_index") is not None:
                r_entry["execution_order_index"] = cmeta["execution_order_index"]
            if cmeta.get("id_history"):
                r_entry["id_history"] = cmeta["id_history"]

            if has_single:
                per_cell_modes[cid].add("single_op")
                r_entry["modes"].append("single_op")
                bucket = samples_map[(cid, "single_op")]
                vals = bucket["vals"]
                svals = sorted(vals)
                zero_ticks = bisect.bisect_right(svals, 0)
                if zero_ticks:
                    r_entry["zero_tick_count"] = zero_ticks
                r_entry["zero_tick_fraction"] = round(zero_ticks / len(vals), 6) if vals else 0.0
                r_entry["percentiles"] = compute_percentiles(vals, sorted_vals=svals)
                r_entry["ccdf"] = build_ccdf_payload(
                    vals, key_cell=key_cell, is_batched=False, batch_size=1, sorted_vals=svals
                )
                r_entry["time_order"] = build_time_order_payload(
                    vals, key_cell=key_cell, is_batched=False, batch_size=1, sorted_vals=svals
                )

            if has_batched:
                per_cell_modes[cid].add("batched_mean")
                r_entry["modes"].append("batched_mean")
                bucket = samples_map[(cid, "batched_mean")]
                bsize = bucket["batch_size"]
                vals = bucket["vals"]
                per_op_means = [v / bsize for v in vals]
                mean_ns_per_op = sum(per_op_means) / len(per_op_means) if per_op_means else 0.0
                r_entry["batch_mean"] = {
                    "batch_size": bsize,
                    "batch_count": len(vals),
                    "mean_ns_per_op": round(mean_ns_per_op, 3),
                    "min_ns_per_op": round(min(per_op_means), 3) if per_op_means else None,
                    "max_ns_per_op": round(max(per_op_means), 3) if per_op_means else None,
                }
                if not has_single:
                    r_entry["ccdf"] = build_ccdf_payload(
                        vals, key_cell=False, is_batched=True, batch_size=bsize
                    )

            if has_sustained:
                per_cell_modes[cid].add("sustained")
                r_entry["modes"].append("sustained")
                bucket = samples_map[(cid, "sustained")]
                cycles_per_batch = bucket["batch_size"]
                vals = bucket["vals"]
                total_elapsed = sum(vals)
                total_cycles = cycles_per_batch * len(vals)
                s_meta = cmeta.get("sustained_metrics") or {}
                if total_elapsed > 0:
                    ns_per_cycle = total_elapsed / total_cycles
                    subs_per_sec = (total_cycles * SUSTAINED_SUBMISSIONS_PER_CYCLE) / (
                        total_elapsed / 1e9
                    )
                    execs_per_sec = (total_cycles * SUSTAINED_EXECUTIONS_PER_CYCLE) / (
                        total_elapsed / 1e9
                    )
                else:
                    ns_per_cycle = 0.0
                    subs_per_sec = 0.0
                    execs_per_sec = 0.0
                r_entry["sustained"] = {
                    "cycles_per_batch": cycles_per_batch,
                    "batch_count": len(vals),
                    "total_cycles": total_cycles,
                    "total_elapsed_ns": total_elapsed,
                    "ns_per_cycle": round(ns_per_cycle, 2),
                    "submissions_per_sec": round(subs_per_sec, 1),
                    "executions_per_sec": round(execs_per_sec, 1),
                    "fills_per_cycle": s_meta.get("fills_per_cycle", SUSTAINED_FILLS_PER_CYCLE),
                    "trades_per_cycle": s_meta.get("trades_per_cycle", SUSTAINED_TRADES_PER_CYCLE),
                    "depth_updates_per_cycle": s_meta.get(
                        "depth_updates_per_cycle", SUSTAINED_DEPTH_UPDATES_PER_CYCLE
                    ),
                }
                r_entry["time_order"] = build_time_order_payload(
                    vals, key_cell=True, is_batched=True, batch_size=cycles_per_batch
                )

            per_cell_runs[cid][rid] = r_entry
        del samples_map, _batches

    all_cell_ids = sorted(set(expected_cell_ids) | observed_cell_ids)
    max_clock_res_ns = max(float(m["clock_resolution_ns"]) for m in run_metas.values())

    cells: dict[str, dict[str, Any]] = {}
    sustained_summary: dict[str, Any] | None = None

    for cid in all_cell_ids:
        if cid in parsed_cache:
            parsed, key_cell = parsed_cache[cid]
        else:
            parsed = parse_cell_id(cid)
            key_cell = is_key_decision_cell(parsed)
        per_run = per_cell_runs.get(cid, {})
        present_runs = [rid for rid in timed_run_ids if rid in per_run]
        missing_runs = [rid for rid in timed_run_ids if rid not in per_run]
        modes_seen = per_cell_modes.get(cid, set())

        # Determine effective mode & resolution gate.
        has_any_single = "single_op" in modes_seen
        has_any_batched = "batched_mean" in modes_seen
        has_any_sustained = "sustained" in modes_seen
        resolution_limited = False
        resolution_reason = ""

        if has_any_sustained:
            effective_mode = "sustained"
        elif has_any_single:
            p50_vals = [
                per_run[rid]["percentiles"]["p50"]
                for rid in present_runs
                if per_run[rid]["percentiles"]["p50"] is not None
            ]
            zero_fracs = [per_run[rid]["zero_tick_fraction"] for rid in present_runs]
            max_zero_frac = max(zero_fracs) if zero_fracs else 0.0
            threshold_ns = 5.0 * max_clock_res_ns
            if p50_vals:
                med_p50 = float(statistics.median(p50_vals))
                if med_p50 < threshold_ns or max_zero_frac > 0.01:
                    resolution_limited = True
                    reasons = []
                    if med_p50 < threshold_ns:
                        reasons.append(
                            f"median p50={med_p50:.1f} ns < 5×res ({threshold_ns:.1f} ns)"
                        )
                    if max_zero_frac > 0.01:
                        reasons.append(
                            f"max zero_tick_fraction={max_zero_frac:.4f} > 0.01"
                        )
                    resolution_reason = "; ".join(reasons)
                    # Suppress single_op per-op percentiles in favor of companion batched_mean.
                    for rid in present_runs:
                        pct = per_run[rid]["percentiles"]
                        for pkey in TAIL_PROBS:
                            pct[pkey] = None
                            pct["suppressed"][pkey] = "res_limited"
                    effective_mode = "batched_mean" if has_any_batched else "single_op"
                else:
                    effective_mode = "single_op"
            else:
                effective_mode = "single_op"
        elif has_any_batched:
            effective_mode = "batched_mean"
        else:
            effective_mode = "missing"

        # Cross-run summaries (never pooled!).
        across_runs: dict[str, Any] = {}
        for pkey in ("p50", "p95", "p99", "p99_9", "raw_min", "raw_max"):
            across_runs[pkey] = summarize_metric_across_runs(
                [(rid, per_run[rid]["percentiles"][pkey]) for rid in present_runs]
            )
        across_runs["batch_mean_ns"] = summarize_metric_across_runs(
            [
                (
                    rid,
                    per_run[rid]["batch_mean"]["mean_ns_per_op"]
                    if per_run[rid]["batch_mean"]
                    else None,
                )
                for rid in present_runs
            ]
        )

        # Validation & allocation summaries for reproduction panel.
        val_info = val_by_cell.get(cid, {})
        modes_map = alloc_by_cell_mode.get(cid, {})
        alloc_info = modes_map.get("single_op") or next(iter(modes_map.values()), None)
        alloc_compact = None
        if alloc_info is not None:
            alloc_compact = {
                "alloc_calls_per_op": alloc_info.get("alloc_calls_per_op", 0),
                "requested_bytes_per_op": alloc_info.get("requested_bytes_per_op", 0),
                "free_calls_per_op": alloc_info.get("free_calls_per_op", 0),
            }
            if alloc_info.get("observable_capacity_before") not in (None, "unknown"):
                alloc_compact["observable_capacity_before"] = alloc_info["observable_capacity_before"]
            if alloc_info.get("observable_capacity_after") not in (None, "unknown"):
                alloc_compact["observable_capacity_after"] = alloc_info["observable_capacity_after"]
            if alloc_info.get("private_capacity_status") not in (None, "unknown"):
                alloc_compact["private_capacity_status"] = alloc_info["private_capacity_status"]
        exp_c = val_info.get("expected_counts")
        obs_c = val_info.get("observed_counts")
        counts_matched = (exp_c == obs_c) if (exp_c is not None and obs_c is not None) else None
        cell_record: dict[str, Any] = {
            "cell_id": cid,
            "group": parsed["group"],
            "boundary": parsed["boundary"],
            "variant": parsed["variant"],
            "side": parsed["side"],
            "params_raw": parsed["params_raw"],
            "params": parsed["params"],
            "d080": is_d080_cell(parsed),
            "key_cell": key_cell,
            "missing": len(present_runs) == 0,
            "missing_runs": missing_runs,
            "effective_mode": effective_mode,
            "resolution_limited": resolution_limited,
            "resolution_reason": resolution_reason,
            "per_run": per_run,
            "across_runs": across_runs,
            "validation": {
                "passed": val_info.get("passed"),
                "fixture_digest": val_info.get("fixture_digest", "unknown"),
                "work_digest": val_info.get("work_digest", "unknown"),
                "snapshot_digest": val_info.get("snapshot_digest", "unknown"),
                **({"counts_matched": counts_matched} if counts_matched is not None else {}),
                **({"observed_counts": obs_c} if obs_c is not None else {}),
                **({"expected_counts": exp_c} if (exp_c is not None and exp_c != obs_c) else {}),
                **({"id_history": val_info["id_history"]} if val_info.get("id_history") else {}),
            },
            "alloc": alloc_compact,
        }
        cells[cid] = cell_record

        if effective_mode == "sustained" and present_runs:
            subs_summary = summarize_metric_across_runs(
                [
                    (rid, per_run[rid]["sustained"]["submissions_per_sec"])
                    for rid in present_runs
                    if per_run[rid]["sustained"]
                ]
            )
            execs_summary = summarize_metric_across_runs(
                [
                    (rid, per_run[rid]["sustained"]["executions_per_sec"])
                    for rid in present_runs
                    if per_run[rid]["sustained"]
                ]
            )
            npc_summary = summarize_metric_across_runs(
                [
                    (rid, per_run[rid]["sustained"]["ns_per_cycle"])
                    for rid in present_runs
                    if per_run[rid]["sustained"]
                ]
            )
            sustained_summary = {
                "cell_id": cid,
                "submissions_per_cycle": SUSTAINED_SUBMISSIONS_PER_CYCLE,
                "executions_per_cycle": SUSTAINED_EXECUTIONS_PER_CYCLE,
                "fills_per_cycle": SUSTAINED_FILLS_PER_CYCLE,
                "trades_per_cycle": SUSTAINED_TRADES_PER_CYCLE,
                "depth_updates_per_cycle": SUSTAINED_DEPTH_UPDATES_PER_CYCLE,
                "submissions_per_sec": subs_summary,
                "executions_per_sec": execs_summary,
                "ns_per_cycle": npc_summary,
                "per_run": {
                    rid: per_run[rid]["sustained"]
                    for rid in present_runs
                    if per_run[rid]["sustained"]
                },
            }

    ranked_effects = _build_paired_effects(cells)
    d080_matrix = _build_d080_matrix(validation, allocations)
    decision_cards = _build_decision_cards(cells, ranked_effects, d080_matrix, allocations)
    cost_estimate = _estimate_b13_cost(cells, run_metas, manifest)

    # Strip internal path helper before persisting.
    manifest_public = {k: v for k, v in manifest.items() if k != "_run_dir"}

    run_diagnostics = []
    for rid in timed_run_ids:
        m = run_metas[rid]
        run_diagnostics.append(
            {
                "run_id": rid,
                "run_index": m.get("run_index"),
                "order_seed": m.get("order_seed"),
                "started_utc": m.get("started_utc"),
                "finished_utc": m.get("finished_utc"),
                "duration_sec": m.get("duration_sec"),
                "status": m.get("status"),
                "clock_resolution_ns": m.get("clock_resolution_ns"),
                "empty_overhead_ns": m.get("empty_overhead_ns"),
                "canary_start": m.get("canary_start"),
                "canary_end": m.get("canary_end"),
                "canary_drift_pct": m.get("canary_drift_pct"),
                "loadavg_before": m.get("loadavg_before"),
                "loadavg_after": m.get("loadavg_after"),
                "power_info": m.get("power_info"),
                "thermal_info": m.get("thermal_info"),
            }
        )

    resolution_limited_cells = [
        cid for cid, c in sorted(cells.items()) if c["resolution_limited"]
    ]
    missing_cells = [cid for cid, c in sorted(cells.items()) if c["missing"]]

    return {
        "schema_version": SCHEMA_VERSION,
        "artifact_id": manifest_public.get("artifact_id", "gojupa-b1-report"),
        "manifest": manifest_public,
        "validation_summary": {
            "passed": bool(validation.get("passed")),
            "oracle_checks_passed": validation.get("oracle_checks_passed"),
            "oracle_checks_total": validation.get("oracle_checks_total"),
            "validated_cells": len(validation.get("cells", [])),
        },
        "allocations_summary": {
            "coverage_statement": allocations.get("coverage_statement", ""),
            "controls": allocations.get("controls", []),
            "controls_passed": all(
                bool(c.get("passed")) for c in allocations.get("controls", [])
            ),
            "d080_passed": bool(allocations.get("d080_passed")),
            "d080_violations": allocations.get("d080_violations", []),
            "d080_matrix": d080_matrix,
        },
        "run_diagnostics": run_diagnostics,
        "stats_contract": {
            "tail_min_samples": TAIL_MIN_SAMPLES,
            "max_clock_resolution_ns": max_clock_res_ns,
            "resolution_threshold_ns": 5.0 * max_clock_res_ns,
            "max_zero_tick_fraction": 0.01,
            "batched_mean_tails_note": (
                "batched_mean reports mean ns/op across batch; individual per-op tails suppressed"
            ),
            "resolution_limited_cells": resolution_limited_cells,
            "missing_cells": missing_cells,
        },
        "decision_cards": decision_cards,
        "ranked_effects": ranked_effects,
        "sustained": sustained_summary,
        "b13_cost_estimate": cost_estimate,
        "cells": cells,
    }
