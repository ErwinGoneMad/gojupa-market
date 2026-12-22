"""Unit and end-to-end tests for Gojupa B1 stats, validation, reporting, and fidelity."""

from __future__ import annotations

import json
import tempfile
import unittest
from pathlib import Path

from benchmarks.report.cli import generate_reports
from benchmarks.report.stats import (
    PRODUCTION_BASELINE_COMMIT,
    SCHEMA_VERSION,
    ValidationError,
    build_summary,
    compute_paired_delta,
    compute_percentiles,
    load_and_validate_run_dir,
    nearest_rank_percentile,
)
from benchmarks.report.verify_fidelity import check_offline_safety, verify_run_dir


def _write_csv(path: Path, rows: list[tuple[str, str, str, int, int, int]]) -> None:
    lines = ["run_id,cell_id,mode,batch_size,sample_idx,elapsed_ns"]
    for rid, cid, mode, bsize, sidx, ns in rows:
        lines.append(f"{rid},{cid},{mode},{bsize},{sidx},{ns}")
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def _make_synthetic_run_dir(
    root: Path,
    *,
    completeness: str = "complete",
    omit_cell_in_run2: str | None = None,
    low_resolution_cell: str | None = None,
    seed: int = 42,
    run_kind: str = "pilot",
) -> Path:
    runs_dir = root / "runs"
    runs_dir.mkdir(parents=True, exist_ok=True)

    cell_defs = [
        ("q1_insert__book__insert_existing_level__buy__P=64_N=512", "single_op", 1, 200, 120),
        ("q1_insert__book__insert_new_level__buy__P=64_N=512", "single_op", 1, 200, 195),
        ("q1_match_state__ladder__match_partial__buy__P=64_N=512", "batched_mean", 10, 50, 420),
        ("q6_ladder_reads__ladder__lowest_price_empty__both__P=0_N=0", "batched_mean", 20, 50, 200),
        ("q2_sweep_grid__book__exact__buy__F=1_L=1", "single_op", 1, 200, 180),
        ("q2_sweep_grid__book__residual__buy__F=1_L=1", "single_op", 1, 200, 240),
        ("q2_sweep_grid__book__exact__buy__F=4_L=1", "single_op", 1, 200, 310),
        ("q2_sweep_grid__book__exact__buy__F=4_L=4", "single_op", 1, 200, 410),
        ("q2_sweep_grid__exchange__exact__buy__F=1_L=1", "single_op", 1, 200, 320),
        ("q2_sweep_grid__exchange__residual__buy__F=1_L=1", "single_op", 1, 200, 390),
        ("q2_sweep_grid__exchange__exact__buy__F=4_L=1", "single_op", 1, 200, 520),
        ("q2_sweep_grid__exchange__exact__buy__F=4_L=4", "single_op", 1, 200, 680),
        ("q3_buffers__book__prior_h0__buy__F=1_H=0_L=1_cap=64", "single_op", 1, 200, 160),
        ("q3_buffers__book__prior_h64__buy__F=1_H=64_L=1_cap=64", "single_op", 1, 200, 164),
        ("q4_routing__exchange__routing_partial_hit__buy__remote=0", "single_op", 1, 200, 260),
        ("q4_routing__exchange__routing_partial_hit__buy__remote=65536", "single_op", 1, 200, 330),
        ("q5_observation__observation__book_snapshot_create__buy__N=64_P=64", "single_op", 1, 200, 420),
        ("q5_observation__observation__book_snapshot_create__buy__N=4096_P=64", "single_op", 1, 200, 18500),
        ("sustained_throughput__sustained__balanced_cycle__both__cycles=1", "sustained", 100, 3, 2_500_000),
    ]
    if low_resolution_cell is not None:
        cell_defs.append((low_resolution_cell, "single_op", 1, 200, 41))

    run_ids = ["pilot-r1", "pilot-r2", "pilot-r3"]
    expected_ids = [c[0] for c in cell_defs]

    val_cells = []
    alloc_cells = []
    for cid, mode, _bsize, _cnt, _base in cell_defs:
        val_cells.append(
            {
                "cell_id": cid,
                "fixture_digest": "0x1122334455667788",
                "work_digest": "0x8877665544332211",
                "snapshot_digest": "0xaabbccddeeff0011",
                "expected_counts": {"execs": 1},
                "observed_counts": {"execs": 1},
                "id_history": {"first_incoming_id": 512},
                "passed": True,
                "error": "",
            }
        )
        is_ladder = "__ladder__" in cid
        alloc_cells.append(
            {
                "cell_id": cid,
                "mode": mode,
                "ops": 1,
                "alloc_calls_per_op": 0 if is_ladder else 1,
                "requested_bytes_per_op": 0 if is_ladder else 64,
                "free_calls_per_op": 0,
                "array_alloc_calls_per_op": 0,
                "aligned_alloc_calls_per_op": 0,
                "sized_delete_calls_per_op": 0,
                "null_deletes_per_op": 0,
                "observable_capacity_before": "unknown",
                "observable_capacity_after": "unknown",
                "private_capacity_status": "unknown",
            }
        )

    manifest = {
        "artifact_id": "test-b1-pilot",
        "schema_version": SCHEMA_VERSION,
        "run_kind": run_kind,
        "completeness": completeness,
        "generator_version": "b1_gen_v1",
        "seed": seed,
        "production_baseline_commit": PRODUCTION_BASELINE_COMMIT,
        "harness_commit": "deadbeef1234567",
        "production_tree_matches": True,
        "src_sha256": "0" * 64,
        "frozen_tests_match": True,
        "cell_count": len(expected_ids),
        "expected_cell_count": len(expected_ids),
        "expected_cell_ids": expected_ids,
        "timed_run_ids": run_ids,
        "failed_runs": [],
        "alloc_run_file": "allocations.json",
        "validation_file": "validation.json",
        "host_env": {
            "cpu_brand": "Test ARM64 CPU",
            "os_version": "macOS Test",
            "compiler": "Apple clang test",
            "cxx_flags": "-O3 -std=c++23",
        },
        "exclusions": ["Synthetic unit test dataset."],
        "config": {"samples": 200, "sustained_seconds": 0.5, "sustained_batches": 3},
    }
    (root / "manifest.json").write_text(json.dumps(manifest), encoding="utf-8")
    (root / "validation.json").write_text(
        json.dumps(
            {
                "schema_version": SCHEMA_VERSION,
                "passed": True,
                "oracle_checks_passed": len(val_cells),
                "oracle_checks_total": len(val_cells),
                "cells": val_cells,
            }
        ),
        encoding="utf-8",
    )
    (root / "allocations.json").write_text(
        json.dumps(
            {
                "schema_version": SCHEMA_VERSION,
                "coverage_statement": "Global operator new/delete only.",
                "controls": [
                    {"name": "zero_work", "passed": True, "alloc_calls": 0, "requested_bytes": 0, "free_calls": 0},
                    {"name": "positive_ordinary", "passed": True, "alloc_calls": 1, "requested_bytes": 16, "free_calls": 1},
                    {"name": "positive_array", "passed": True, "alloc_calls": 1, "requested_bytes": 64, "free_calls": 1, "array_alloc_calls": 1},
                    {"name": "positive_aligned", "passed": True, "alloc_calls": 1, "requested_bytes": 128, "free_calls": 1, "aligned_alloc_calls": 1},
                ],
                "d080_passed": True,
                "d080_violations": [],
                "cells": alloc_cells,
            }
        ),
        encoding="utf-8",
    )

    for r_idx, rid in enumerate(run_ids, start=1):
        csv_rows: list[tuple[str, str, str, int, int, int]] = []
        meta_cells = []
        batch_records = []
        for c_idx, (cid, mode, bsize, cnt, base) in enumerate(cell_defs):
            if r_idx == 2 and omit_cell_in_run2 == cid:
                continue
            drift = (r_idx - 2) * 3
            comp_bsize: int | None = None
            comp_cnt = 0
            if cid == low_resolution_cell:
                # Below 5 * 41ns = 205ns clock resolution gate; companion batched_mean emitted!
                comp_bsize = 10
                comp_cnt = 50
                for sidx in range(cnt):
                    val = 41 if sidx % 5 != 0 else 0  # 20% zero ticks & < 205ns
                    csv_rows.append((rid, cid, "single_op", 1, sidx, val))
                for sidx in range(comp_cnt):
                    csv_rows.append((rid, cid, "batched_mean", comp_bsize, sidx, 120 + r_idx * 5))
            else:
                for sidx in range(cnt):
                    val = max(1, base + drift + (sidx % 7))
                    if mode == "single_op" and sidx == cnt - 3:
                        val = base + 50_000 + r_idx * 1000  # extreme outlier retained!
                    csv_rows.append((rid, cid, mode, bsize, sidx, val))
            meta_cells.append(
                {
                    "cell_id": cid,
                    "measurement_mode": mode,
                    "batch_size": bsize,
                    "sample_count": cnt,
                    "cell_wall_sec": 0.15,
                    "warmup_wall_sec": 0.02,
                    "primary_wall_sec": 0.08,
                    "companion_wall_sec": 0.05 if comp_cnt > 0 else 0.0,
                    "companion_batch_size": comp_bsize,
                    "companion_sample_count": comp_cnt,
                    "warmup_first_half_median_ns": base,
                    "warmup_second_half_median_ns": base + 1,
                    "batch_verifications_passed": 1,
                    "batch_verifications_total": 1,
                    "estimated_peak_batch_bytes": 1024,
                    "observable_capacity_before": "unknown",
                    "observable_capacity_after": "unknown",
                    "private_capacity_status": "unknown",
                    "execution_order_index": c_idx,
                    "id_history": {"first_incoming_id": 512},
                }
            )
            batch_records.append(
                {
                    "cell_id": cid,
                    "mode": mode,
                    "batch_idx": 0,
                    "ops": cnt if mode == "single_op" else bsize,
                    "total_elapsed_ns": cnt * base,
                    "digest_ok": True,
                    "counts_ok": True,
                    "expected_work_digest": "0x8877665544332211",
                    "observed_work_digest": "0x8877665544332211",
                }
            )
        _write_csv(runs_dir / f"{rid}.samples.csv", csv_rows)
        (runs_dir / f"{rid}.batches.json").write_text(
            json.dumps(
                {
                    "schema_version": SCHEMA_VERSION,
                    "run_id": rid,
                    "batches": batch_records,
                }
            ),
            encoding="utf-8",
        )
        meta = {
            "schema_version": SCHEMA_VERSION,
            "run_id": rid,
            "run_index": r_idx,
            "order_seed": seed + r_idx,
            "started_utc": "2026-12-22T19:00:00Z",
            "finished_utc": "2026-12-22T19:00:05Z",
            "duration_sec": 5.0,
            "status": "ok",
            "clock_resolution_ns": 41,
            "empty_overhead_ns": 41,
            "canary_start": 300,
            "canary_end": 302,
            "canary_drift_pct": 0.67,
            "loadavg_before": "1.20",
            "loadavg_after": "1.25",
            "power_info": "AC Power",
            "thermal_info": "nominal",
            "config": {
                "samples": 200,
                "sweep_samples": None,
                "batch_samples": 50,
                "warmup": 1000,
                "sustained_seconds": 0.5,
                "sustained_batches": 3,
                "companion_batches": True,
            },
            "cells": meta_cells,
        }
        (runs_dir / f"{rid}.meta.json").write_text(json.dumps(meta), encoding="utf-8")
    return root


class TestStatsMath(unittest.TestCase):
    def test_nearest_rank_exact_boundaries(self) -> None:
        # 1-indexed integers 1..n make nearest-rank equal exact rank ceil(p*n).
        cases = [
            (100, {"p50": None, "p95": None, "p99": None, "p99_9": None}),
            (199, {"p50": None, "p95": None, "p99": None, "p99_9": None}),
            (200, {"p50": 100, "p95": None, "p99": None, "p99_9": None}),
            (1999, {"p50": 1000, "p95": None, "p99": None, "p99_9": None}),
            (2000, {"p50": 1000, "p95": 1900, "p99": None, "p99_9": None}),
            (9999, {"p50": 5000, "p95": 9500, "p99": None, "p99_9": None}),
            (10000, {"p50": 5000, "p95": 9500, "p99": 9900, "p99_9": None}),
            (99999, {"p50": 50000, "p95": 95000, "p99": 99000, "p99_9": None}),
            (100000, {"p50": 50000, "p95": 95000, "p99": 99000, "p99_9": 99900}),
        ]
        for n, expected in cases:
            vals = list(range(1, n + 1))
            res = compute_percentiles(vals)
            self.assertEqual(res["n"], n)
            self.assertEqual(res["raw_min"], 1)
            self.assertEqual(res["raw_max"], n)
            for key, exp_val in expected.items():
                self.assertEqual(res[key], exp_val, f"Failed for n={n}, key={key}")
                if exp_val is None:
                    self.assertIn(key, res["suppressed"])
                    self.assertIn(f"n={n}<", res["suppressed"][key])
                else:
                    self.assertNotIn(key, res["suppressed"])

    def test_nearest_rank_never_interpolates(self) -> None:
        sorted_vals = [10, 20, 30, 40, 50]
        self.assertEqual(nearest_rank_percentile(sorted_vals, 0.5), 30.0)
        self.assertEqual(nearest_rank_percentile(sorted_vals, 0.01), 10.0)
        self.assertEqual(nearest_rank_percentile(sorted_vals, 0.99), 50.0)

    def test_outlier_retained_and_never_pooled(self) -> None:
        # Three runs of 200 samples where run1 is fast, run2 is mid with extreme spike, run3 is slow.
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            _make_synthetic_run_dir(root)
            cid = "q2_sweep_grid__book__exact__buy__F=1_L=1"
            # Overwrite with distinct run distributions whose pooled p50 != median of per-run p50s.
            runs_dir = root / "runs"
            for rid, base, outlier in [("pilot-r1", 100, 999999), ("pilot-r2", 500, 888888), ("pilot-r3", 900, 777777)]:
                csv_path = runs_dir / f"{rid}.samples.csv"
                lines = csv_path.read_text(encoding="utf-8").splitlines()
                new_lines = [lines[0]]
                idx = 0
                for ln in lines[1:]:
                    if f",{cid}," in ln:
                        val = outlier if idx == 199 else (base + (0 if idx < 100 else 10))
                        parts = ln.split(",")
                        parts[5] = str(val)
                        new_lines.append(",".join(parts))
                        idx += 1
                    else:
                        new_lines.append(ln)
                csv_path.write_text("\n".join(new_lines) + "\n", encoding="utf-8")

            summary = build_summary(root)
            cell = summary["cells"][cid]
            self.assertEqual(cell["per_run"]["pilot-r1"]["percentiles"]["raw_max"], 999999)
            self.assertEqual(cell["per_run"]["pilot-r2"]["percentiles"]["raw_max"], 888888)
            self.assertEqual(cell["per_run"]["pilot-r3"]["percentiles"]["raw_max"], 777777)
            self.assertEqual(cell["across_runs"]["p50"]["median"], 500)
            self.assertEqual(cell["across_runs"]["p50"]["min"], 100)
            self.assertEqual(cell["across_runs"]["p50"]["max"], 900)
            # Confirm p99 suppressed at n=200.
            self.assertIsNone(cell["across_runs"]["p99"]["median"])

    def test_paired_delta_cross_boundary_raises(self) -> None:
        cell_book = {
            "cell_id": "a",
            "boundary": "book",
            "group": "q2_sweep_grid",
            "run_order": ["r1"],
            "per_run": {"r1": {"percentiles": {"p50": 100}}},
        }
        cell_ex = {
            "cell_id": "b",
            "boundary": "exchange",
            "group": "q2_sweep_grid",
            "run_order": ["r1"],
            "per_run": {"r1": {"percentiles": {"p50": 200}}},
        }
        with self.assertRaises(ValueError):
            compute_paired_delta(cell_book, cell_ex, "p50")

    def test_paired_delta_consistency_and_spread(self) -> None:
        a = {
            "cell_id": "a",
            "boundary": "book",
            "group": "g",
            "run_order": ["r1", "r2", "r3"],
            "per_run": {
                "r1": {"percentiles": {"p50": 100}},
                "r2": {"percentiles": {"p50": 105}},
                "r3": {"percentiles": {"p50": 110}},
            },
        }
        b = {
            "cell_id": "b",
            "boundary": "book",
            "group": "g",
            "run_order": ["r1", "r2", "r3"],
            "per_run": {
                "r1": {"percentiles": {"p50": 150}},
                "r2": {"percentiles": {"p50": 152}},
                "r3": {"percentiles": {"p50": 160}},
            },
        }
        d = compute_paired_delta(a, b, "p50")
        self.assertEqual(d["median_delta"], 50.0)
        self.assertEqual(d["min_delta"], 47.0)
        self.assertEqual(d["max_delta"], 50.0)
        self.assertTrue(d["direction_consistent"])
        self.assertTrue(d["exceeds_run_spread"])

    def test_resolution_gate_triggers_batched_fallback(self) -> None:
        low_cid = "q1_insert__ladder__insert_existing_level__buy__P=64_N=512"
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            _make_synthetic_run_dir(root, low_resolution_cell=low_cid)
            summary = build_summary(root)
            cell = summary["cells"][low_cid]
            self.assertTrue(cell["resolution_limited"])
            self.assertEqual(cell["effective_mode"], "batched_mean")
            for rid in ("pilot-r1", "pilot-r2", "pilot-r3"):
                self.assertIsNone(cell["per_run"][rid]["percentiles"]["p50"])
                self.assertIsNotNone(cell["per_run"][rid]["batch_mean"])
            self.assertEqual(cell["across_runs"]["batch_mean_ns"]["median"], 13.0)


class TestValidationAndNegativeControls(unittest.TestCase):
    def test_rejects_malformed_json(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            _make_synthetic_run_dir(root)
            (root / "manifest.json").write_text("{bad json", encoding="utf-8")
            with self.assertRaises(ValidationError):
                load_and_validate_run_dir(root)

    def test_rejects_non_integer_elapsed_ns(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            _make_synthetic_run_dir(root)
            csv_p = root / "runs" / "pilot-r1.samples.csv"
            txt = csv_p.read_text(encoding="utf-8").replace(",120\n", ",120.5\n", 1)
            csv_p.write_text(txt, encoding="utf-8")
            with self.assertRaises(ValidationError):
                load_and_validate_run_dir(root)

    def test_rejects_wrong_schema_version(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            _make_synthetic_run_dir(root)
            mp = root / "manifest.json"
            m = json.loads(mp.read_text(encoding="utf-8"))
            m["schema_version"] = "gojupa.b1.v0"
            mp.write_text(json.dumps(m), encoding="utf-8")
            with self.assertRaises(ValidationError):
                load_and_validate_run_dir(root)

    def test_rejects_mismatched_commit_and_seed(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            _make_synthetic_run_dir(root)
            mp = root / "runs" / "pilot-r2.meta.json"
            meta = json.loads(mp.read_text(encoding="utf-8"))
            meta["seed"] = 999
            mp.write_text(json.dumps(meta), encoding="utf-8")
            with self.assertRaises(ValidationError):
                load_and_validate_run_dir(root)

        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            _make_synthetic_run_dir(root)
            vp = root / "validation.json"
            val = json.loads(vp.read_text(encoding="utf-8"))
            val["production_baseline_commit"] = "0000000"
            vp.write_text(json.dumps(val), encoding="utf-8")
            with self.assertRaises(ValidationError):
                load_and_validate_run_dir(root)

    def test_rejects_partial_data_marked_complete(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            _make_synthetic_run_dir(
                root,
                completeness="complete",
                omit_cell_in_run2="q2_sweep_grid__book__exact__buy__F=4_L=4",
            )
            with self.assertRaises(ValidationError):
                load_and_validate_run_dir(root)

    def test_partial_dataset_renders_cleanly_with_markers(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            missing_cid = "q2_sweep_grid__book__exact__buy__F=4_L=4"
            _make_synthetic_run_dir(root, completeness="partial", omit_cell_in_run2=missing_cid)
            # Also drop it from pilot-r1 & pilot-r3 (CSV, meta, and batches) so it's completely absent in heatmap.
            for rid in ("pilot-r1", "pilot-r3"):
                p = root / "runs" / f"{rid}.samples.csv"
                lines = [ln for ln in p.read_text(encoding="utf-8").splitlines() if f",{missing_cid}," not in ln]
                p.write_text("\n".join(lines) + "\n", encoding="utf-8")
                mp = root / "runs" / f"{rid}.meta.json"
                meta = json.loads(mp.read_text(encoding="utf-8"))
                meta["cells"] = [c for c in meta["cells"] if c["cell_id"] != missing_cid]
                mp.write_text(json.dumps(meta), encoding="utf-8")
                bp = root / "runs" / f"{rid}.batches.json"
                bdoc = json.loads(bp.read_text(encoding="utf-8"))
                bdoc["batches"] = [b for b in bdoc["batches"] if b["cell_id"] != missing_cid]
                bp.write_text(json.dumps(bdoc), encoding="utf-8")
            outputs = generate_reports(root, root)
            html_text = outputs["html"].read_text(encoding="utf-8")
            svg_text = outputs["svg"].read_text(encoding="utf-8")
            self.assertIn("INCOMPLETE / PARTIAL DATASET", html_text)
            self.assertIn("MISS", svg_text)
            self.assertEqual(verify_run_dir(root), [])

    def test_rejects_removed_single_csv_observation_at_start_middle_end(self) -> None:
        target_cid = "q2_sweep_grid__book__exact__buy__F=1_L=1"
        for drop_idx in (0, 100, 199):
            with self.subTest(drop_idx=drop_idx), tempfile.TemporaryDirectory() as tmp:
                root = Path(tmp)
                _make_synthetic_run_dir(root)
                csv_p = root / "runs" / "pilot-r1.samples.csv"
                lines = csv_p.read_text(encoding="utf-8").splitlines()
                needle = f"pilot-r1,{target_cid},single_op,1,{drop_idx},"
                filtered = [ln for ln in lines if not ln.startswith(needle)]
                self.assertEqual(len(filtered), len(lines) - 1)
                csv_p.write_text("\n".join(filtered) + "\n", encoding="utf-8")
                with self.assertRaises(ValidationError):
                    load_and_validate_run_dir(root)

    def test_rejects_removed_companion_csv_observation(self) -> None:
        low_cid = "q1_insert__book__insert_existing_level__sell__P=64_N=512"
        for drop_idx in (0, 25, 49):
            with self.subTest(drop_idx=drop_idx), tempfile.TemporaryDirectory() as tmp:
                root = Path(tmp)
                _make_synthetic_run_dir(root, low_resolution_cell=low_cid)
                csv_p = root / "runs" / "pilot-r2.samples.csv"
                lines = csv_p.read_text(encoding="utf-8").splitlines()
                needle = f"pilot-r2,{low_cid},batched_mean,10,{drop_idx},"
                filtered = [ln for ln in lines if not ln.startswith(needle)]
                self.assertEqual(len(filtered), len(lines) - 1)
                csv_p.write_text("\n".join(filtered) + "\n", encoding="utf-8")
                with self.assertRaises(ValidationError):
                    load_and_validate_run_dir(root)

    def test_rejects_deleted_or_corrupted_batches_json_and_combined_tamper(self) -> None:
        # 1. Deleting an entire run's batches.json must fail both reporter and fidelity verifier.
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            _make_synthetic_run_dir(root)
            generate_reports(root, root)
            (root / "runs" / "pilot-r2.batches.json").unlink()
            with self.assertRaises(ValidationError):
                load_and_validate_run_dir(root)
            errs = verify_run_dir(root)
            self.assertTrue(any("pilot-r2.batches.json" in e for e in errs), errs)

        # 2. Removing one record from batches.json must fail.
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            _make_synthetic_run_dir(root)
            bp = root / "runs" / "pilot-r1.batches.json"
            bdoc = json.loads(bp.read_text(encoding="utf-8"))
            bdoc["batches"].pop()
            bp.write_text(json.dumps(bdoc), encoding="utf-8")
            with self.assertRaises(ValidationError):
                load_and_validate_run_dir(root)

        # 3. Failing digest_ok or mismatched digest in batches.json must fail.
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            _make_synthetic_run_dir(root)
            bp = root / "runs" / "pilot-r1.batches.json"
            bdoc = json.loads(bp.read_text(encoding="utf-8"))
            bdoc["batches"][0]["observed_work_digest"] = "0x0000000000000001"
            bp.write_text(json.dumps(bdoc), encoding="utf-8")
            with self.assertRaises(ValidationError):
                load_and_validate_run_dir(root)

        # 4. Exact PR #13 Finding 2 scenario: 1 CSV row removed + 1 run's batches.json deleted.
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            _make_synthetic_run_dir(root)
            csv_p = root / "runs" / "pilot-r1.samples.csv"
            lines = csv_p.read_text(encoding="utf-8").splitlines()
            lines.pop(5)
            csv_p.write_text("\n".join(lines) + "\n", encoding="utf-8")
            (root / "runs" / "pilot-r3.batches.json").unlink()
            with self.assertRaises(ValidationError):
                generate_reports(root, root)


class TestEndToEndAndOfflineFidelity(unittest.TestCase):
    def test_end_to_end_generate_regen_and_verify_fidelity(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            run_dir = Path(tmp) / "run"
            regen_dir = Path(tmp) / "regen"
            _make_synthetic_run_dir(run_dir)
            outputs = generate_reports(run_dir, run_dir)
            generate_reports(run_dir, regen_dir)

            html_text = outputs["html"].read_text(encoding="utf-8")
            svg_text = outputs["svg"].read_text(encoding="utf-8")
            self.assertEqual(check_offline_safety(html_text, svg_text), [])
            self.assertIn("PILOT ONLY — NOT THE B1.3 BASELINE", html_text)
            self.assertIn("B1 PILOT", svg_text)
            self.assertIn("D080 PASS", svg_text)
            self.assertIn("Export Filtered CSV", html_text)

            # Full independent fidelity check including byte-for-byte regeneration equality.
            errs = verify_run_dir(run_dir, regen_dir)
            self.assertEqual(errs, [], f"Fidelity errors: {errs}")

    def test_d080_dual_mode_catches_steady_trace_violation(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            _make_synthetic_run_dir(root)
            ap = root / "allocations.json"
            doc = json.loads(ap.read_text(encoding="utf-8"))
            doc["cells"].append(
                {
                    "cell_id": "q1_match_state__ladder__match_partial__buy__P=64_N=512",
                    "mode": "d080_steady_trace",
                    "ops": 512,
                    "alloc_calls_per_op": 0.25,
                    "requested_bytes_per_op": 16.0,
                    "free_calls_per_op": 0.0,
                }
            )
            ap.write_text(json.dumps(doc), encoding="utf-8")
            summary = build_summary(root)
            rows = [
                r
                for r in summary["allocations_summary"]["d080_matrix"]
                if r["cell_id"] == "q1_match_state__ladder__match_partial__buy__P=64_N=512"
            ]
            self.assertEqual(len(rows), 1)
            self.assertEqual(rows[0]["alloc_calls_per_op"], 0)
            self.assertEqual(rows[0]["steady_trace"]["alloc_calls_per_op"], 0.25)
            self.assertFalse(rows[0]["passed"])
            self.assertEqual(summary["allocations_summary"]["d080_matrix"][0]["status"] in {"pass", "fail"}, True)

    def test_sweep_samples_forwarded_by_run_b1(self) -> None:
        from unittest.mock import patch
        import benchmarks.run_b1 as run_b1

        captured: list[str] = []

        def fake_subproc(cmd: list[str], extra_env: dict[str, str] | None = None) -> int:
            captured.extend(cmd)
            return 0

        with tempfile.TemporaryDirectory() as tmp, patch.object(run_b1, "_run_subprocess", side_effect=fake_subproc):
            rc = run_b1.main([
                "run-timed", "--run-id", "t1", "--run-index", "1",
                "--samples", "10000", "--sweep-samples", "100000",
                "--out-dir", tmp,
            ])
        self.assertEqual(rc, 0)
        self.assertIn("--sweep-samples=100000", captured)

    def test_weighted_cost_estimate_and_no_batch_mean_mixing_in_svg(self) -> None:
        res_sweep = "q2_sweep_grid__book__exact__buy__F=1_L=1"
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            _make_synthetic_run_dir(root, low_resolution_cell=None)
            # Mark F=1,L=1 book sweep below clock resolution gate with a companion batch mean.
            for rid in ("pilot-r1", "pilot-r2", "pilot-r3"):
                csv_p = root / "runs" / f"{rid}.samples.csv"
                lines = csv_p.read_text(encoding="utf-8").splitlines()
                new_lines = [lines[0]]
                for ln in lines[1:]:
                    if f",{res_sweep},single_op," in ln:
                        parts = ln.split(",")
                        parts[5] = "41"
                        new_lines.append(",".join(parts))
                    else:
                        new_lines.append(ln)
                for bidx in range(50):
                    new_lines.append(f"{rid},{res_sweep},batched_mean,16,{bidx},2400")
                csv_p.write_text("\n".join(new_lines) + "\n", encoding="utf-8")
                mp = root / "runs" / f"{rid}.meta.json"
                meta = json.loads(mp.read_text(encoding="utf-8"))
                for c in meta["cells"]:
                    is_sw = "q2_sweep_grid" in c["cell_id"]
                    c["warmup_wall_sec"] = 0.05
                    c["primary_wall_sec"] = 1.0 if is_sw else 0.1
                    c["companion_wall_sec"] = 0.5 if c["cell_id"] == res_sweep else 0.0
                    c["cell_wall_sec"] = c["warmup_wall_sec"] + c["primary_wall_sec"] + c["companion_wall_sec"]
                    if c["cell_id"] == res_sweep:
                        c["companion_batch_size"] = 16
                        c["companion_sample_count"] = 50
                mp.write_text(json.dumps(meta), encoding="utf-8")
            outputs = generate_reports(root, root)
            summary = json.loads(outputs["summary"].read_text(encoding="utf-8"))
            self.assertTrue(summary["b13_cost_estimate"]["weighted_by_cell_wall_sec"])
            self.assertTrue(summary["b13_cost_estimate"]["split_phase_timings"])
            self.assertGreater(
                summary["b13_cost_estimate"]["empirical_sweep_ms_per_sample"],
                summary["b13_cost_estimate"]["empirical_other_ms_per_sample"],
            )
            svg_text = outputs["svg"].read_text(encoding="utf-8")
            self.assertIn(">RES<", svg_text)
            self.assertIn("no batch mean mixed", svg_text)

    def test_write_manifest_resumable_pipeline_and_b13_commands(self) -> None:
        import io
        from contextlib import redirect_stdout
        import benchmarks.run_b1 as run_b1
        from benchmarks.report.stats import build_b13_resumable_commands

        # 1. Verify print-b13-commands and stats.build_b13_resumable_commands agree verbatim and include write-manifest.
        buf = io.StringIO()
        with redirect_stdout(buf):
            rc = run_b1.main(["print-b13-commands", "--seed", "42", "--out-dir", "artifacts/b1-3"])
        self.assertEqual(rc, 0)
        printed_cmds = [ln for ln in buf.getvalue().splitlines() if ln and not ln.startswith("#")]
        expected_cmds = build_b13_resumable_commands(out_dir="artifacts/b1-3", seed=42)
        self.assertEqual(printed_cmds, expected_cmds)
        idx_manifest = next(i for i, c in enumerate(printed_cmds) if " write-manifest " in c)
        idx_report = next(i for i, c in enumerate(printed_cmds) if " report " in c)
        self.assertEqual(idx_manifest + 1, idx_report)

        # 2. Verify write-manifest works end-to-end on a run_dir lacking manifest.json.
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            _make_synthetic_run_dir(root)
            (root / "manifest.json").unlink()
            # Without manifest.json, report must fail.
            with self.assertRaises(ValidationError):
                generate_reports(root, root)
            # Missing an expected run must fail without --allow-partial.
            rc_missing = run_b1.main([
                "write-manifest", "--run-dir", str(root), "--run-kind", "full",
                "--seed", "42", "--expected-run-ids", "pilot-r1,pilot-r2,pilot-r3,pilot-r4",
                "--expected-cell-count", "19",
            ])
            self.assertEqual(rc_missing, 2)
            self.assertFalse((root / "manifest.json").exists())
            partial = ["write-manifest", "--run-dir", str(root), "--run-kind", "pilot",
                       "--expected-run-ids", "pilot-r1,pilot-r2,pilot-r3,pilot-r4",
                       "--expected-cell-count", "19", "--allow-partial"]
            self.assertEqual(run_b1.main(partial), 0)
            self.assertEqual(json.loads((root / "manifest.json").read_text())["completeness"], "partial")
            (root / "manifest.json").unlink()
            # A reduced campaign can be complete only as a pilot.
            args = ["write-manifest", "--run-dir", str(root), "--seed", "42",
                    "--expected-run-ids", "pilot-r1,pilot-r2,pilot-r3",
                    "--expected-cell-count", "19"]
            self.assertEqual(run_b1.main(args + ["--run-kind", "full"]), 2)
            self.assertFalse((root / "manifest.json").exists())
            self.assertEqual(run_b1.main(args + ["--run-kind", "pilot"]), 0)
            outputs = generate_reports(root, root)
            self.assertIn("PILOT ONLY", outputs["html"].read_text())
            self.assertEqual(verify_run_dir(root), [])
            path = root / "manifest.json"
            manifest = json.loads(path.read_text())
            manifest["run_kind"] = "full"
            path.write_text(json.dumps(manifest))
            with self.assertRaisesRegex(ValidationError, "B1.3"):
                generate_reports(root, root)

    def test_full_campaign_minimums(self) -> None:
        from benchmarks.report.stats import validate_full_campaign

        cfg = dict(samples=10000, sweep_samples=100000, warmup=1000, batch_samples=500,
                   sustained_seconds=1.0, sustained_batches=5, companion_batches=True)
        cells = [{"cell_id": str(i)} for i in range(278)]
        cells[-1].update(measurement_mode="sustained", sustained_metrics={
            "batches": [{"batch_elapsed_ns": 10**9} for _ in range(5)]})
        runs = [dict(config=cfg, seed=42, run_index=i, order_seed=42+i,
                     status="ok", cells=cells) for i in range(1, 6)]
        validation = dict(cells=cells, passed=True)
        allocation = dict(d080_passed=True, controls=[dict(passed=True)])

        def check():
            validate_full_campaign(42, "complete", 278, validation, allocation, runs)

        check()
        for key in cfg:
            with self.subTest(key=key):
                old = cfg[key]
                cfg[key] = False if key == "companion_batches" else old - 1
                with self.assertRaises(ValidationError):
                    check()
                cfg[key] = old
        cells[-1]["sustained_metrics"]["batches"][0]["batch_elapsed_ns"] -= 1
        with self.assertRaises(ValidationError):
            check()
        cells[-1]["sustained_metrics"]["batches"][0]["batch_elapsed_ns"] += 1
        runs[-1] = runs[0]
        with self.assertRaises(ValidationError):
            check()

    def test_b13_estimator_accounts_for_both_primary_and_companion_work(self) -> None:
        # Resolution-limited single_op cell (other_single) PLUS resolution-limited sweep cell.
        low_other = "q1_insert__book__insert_existing_level__sell__P=64_N=512"
        low_sweep = "q2_sweep_grid__book__exact__buy__F=1_L=1"
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            _make_synthetic_run_dir(root, low_resolution_cell=low_other)
            for rid in ("pilot-r1", "pilot-r2", "pilot-r3"):
                csv_p = root / "runs" / f"{rid}.samples.csv"
                lines = csv_p.read_text(encoding="utf-8").splitlines()
                new_lines = [lines[0]]
                for ln in lines[1:]:
                    if f",{low_sweep},single_op," in ln:
                        parts = ln.split(",")
                        parts[5] = "41"
                        new_lines.append(",".join(parts))
                    else:
                        new_lines.append(ln)
                for bidx in range(50):
                    new_lines.append(f"{rid},{low_sweep},batched_mean,64,{bidx},3200")
                csv_p.write_text("\n".join(new_lines) + "\n", encoding="utf-8")

                mp = root / "runs" / f"{rid}.meta.json"
                meta = json.loads(mp.read_text(encoding="utf-8"))
                cell_wall_sum = 0.0
                for c in meta["cells"]:
                    cid = c["cell_id"]
                    c["warmup_wall_sec"] = 0.01
                    if cid == low_sweep:
                        c["primary_wall_sec"] = 0.02   # scales 100000/200 = 500x -> 10.0s
                        c["companion_wall_sec"] = 2.0  # scales 500/50 = 10x -> 20.0s (NOT 500x!)
                        c["companion_batch_size"] = 64
                        c["companion_sample_count"] = 50
                    elif cid == low_other:
                        c["primary_wall_sec"] = 0.04   # scales 10000/200 = 50x -> 2.0s (NOT 10x!)
                        c["companion_wall_sec"] = 1.0  # scales 500/50 = 10x -> 10.0s
                    elif c["measurement_mode"] == "sustained":
                        c["primary_wall_sec"] = 1.5    # scales (5*1.0)/(3*0.5) -> 5.0s
                        c["companion_wall_sec"] = 0.0
                    elif cid.startswith("q2_sweep_grid__"):
                        c["primary_wall_sec"] = 0.02   # scales 500x -> 10.0s
                        c["companion_wall_sec"] = 0.0
                    elif c["measurement_mode"] == "single_op":
                        c["primary_wall_sec"] = 0.02   # scales 50x -> 1.0s
                        c["companion_wall_sec"] = 0.0
                    else:
                        c["primary_wall_sec"] = 0.05   # native batched: scales 500/50 = 10x -> 0.5s
                        c["companion_wall_sec"] = 0.0
                    c["cell_wall_sec"] = c["warmup_wall_sec"] + c["primary_wall_sec"] + c["companion_wall_sec"]
                    cell_wall_sum += c["cell_wall_sec"]
                meta["duration_sec"] = round(cell_wall_sum + 2.0, 4)  # exactly 2.0s fixed overhead
                mp.write_text(json.dumps(meta), encoding="utf-8")

            summary = build_summary(root)
            ce = summary["b13_cost_estimate"]
            # Planned buckets in _make_synthetic_run_dir + low_other (20 cells total):
            # 8 sweeps, 9 other single_op (including low_other!), 2 native batched, 1 sustained.
            self.assertEqual(ce["b13_sweep_cells"], 8)
            self.assertEqual(ce["b13_other_single_cells"], 9)
            self.assertEqual(ce["b13_batched_cells"], 2)
            self.assertEqual(ce["b13_sustained_cells"], 1)
            self.assertEqual(ce["b13_companion_cells"], 2)
            self.assertEqual(ce["b13_companion_sweep_cells"], 1)
            self.assertEqual(ce["b13_companion_other_single_cells"], 1)

            exp_primary_per_run = 8 * 100_000 + 9 * 10_000 + 2 * 500 + 1 * 5
            exp_comp_per_run = 2 * 500
            self.assertEqual(ce["b13_primary_samples_per_run"], exp_primary_per_run)
            self.assertEqual(ce["b13_companion_samples_per_run"], exp_comp_per_run)
            self.assertEqual(ce["b13_samples_per_run"], exp_primary_per_run + exp_comp_per_run)
            self.assertEqual(ce["b13_total_samples"], 5 * (exp_primary_per_run + exp_comp_per_run))
            self.assertEqual(ce["b13_primary_only_total_samples"], 5 * exp_primary_per_run)

            # Exact split wall-clock check:
            # primary = 8*10.0 + 1*2.0 + 8*1.0 + 2*0.5 + 5.0 = 96.0s
            # companion = 20.0 + 10.0 = 30.0s (NOT 500*2.0 = 1000s!)
            # warmup = 20 * 0.01 = 0.2s
            # fixed overhead = 2.0s
            self.assertAlmostEqual(ce["estimated_primary_sec_per_run"], 96.0, places=2)
            self.assertAlmostEqual(ce["estimated_companion_sec_per_run"], 30.0, places=2)
            self.assertAlmostEqual(ce["estimated_warmup_sec_per_run"], 0.2, places=2)
            self.assertAlmostEqual(ce["estimated_run_overhead_sec"], 2.0, places=2)
            self.assertAlmostEqual(ce["estimated_run_minutes"], 128.2 / 60.0, places=2)
            self.assertAlmostEqual(ce["estimated_primary_only_run_minutes"], 98.2 / 60.0, places=2)


if __name__ == "__main__":
    unittest.main()
