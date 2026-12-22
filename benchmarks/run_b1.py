#!/usr/bin/env python3
"""Orchestrator for Gojupa B1.2/B1.3 benchmark validation, allocation, timed runs, and reporting."""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import platform
import re
import subprocess
import sys
from pathlib import Path
from typing import Any

# Support running as `python3 benchmarks/run_b1.py` from repo root or elsewhere.
REPO_ROOT = Path(__file__).resolve().parent.parent
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from benchmarks.report.cli import generate_reports
from benchmarks.report.stats import (
    ValidationError,
    validate_full_campaign,
    DEFAULT_EXPECTED_CELL_COUNT,
    EXPECTED_GENERATOR_VERSION,
    FROZEN_TEST_COMMIT,
    PRODUCTION_BASELINE_COMMIT,
    SCHEMA_VERSION,
    build_b13_resumable_commands,
    build_summary,
)

DEFAULT_BUILD_DIR = REPO_ROOT / "build" / "bench-release"
BASE_EXCLUSIONS = [
    "Fixture generation, seeding, validation, serialization, and chart rendering are excluded from timers.",
    "No network, FIX parsing, client sessions, queuing, or open-loop arrival latency is measured.",
    "Allocation instrumentation runs in a separate binary (gojupa_b1_alloc) with zero hook overhead in timed runs.",
    "Private Exchange/RecordingEventSink capacities and hash bucket counts are not observable and are marked 'unknown'.",
    "Direct malloc/calloc/realloc/free, mmap/munmap, and OS page faults are outside global operator new/delete coverage.",
]
PILOT_ONLY_EXCLUSION = (
    "Pilot runs validate the harness and visualization pipeline only; a pilot is never the B1.3 baseline."
)
DEFAULT_EXCLUSIONS = [*BASE_EXCLUSIONS, PILOT_ONLY_EXCLUSION]


def _run_capture(cmd: list[str], cwd: Path | None = None) -> str:
    try:
        res = subprocess.run(
            cmd,
            cwd=str(cwd) if cwd else None,
            capture_output=True,
            text=True,
            check=False,
            timeout=15,
        )
        if res.returncode == 0:
            return res.stdout.strip()
    except (OSError, subprocess.SubprocessError):
        pass
    return ""


def compute_src_sha256(src_dir: Path | None = None) -> str:
    """Compute combined SHA-256 over sorted `src/*.hpp` headers."""
    root = src_dir if src_dir is not None else (REPO_ROOT / "src")
    h = hashlib.sha256()
    for p in sorted(root.glob("*.hpp")):
        h.update(p.name.encode("utf-8"))
        h.update(b"\0")
        h.update(p.read_bytes())
        h.update(b"\0")
    return h.hexdigest()


def check_git_tree_matches(commit: str, paths: list[str]) -> bool:
    try:
        res = subprocess.run(
            ["git", "diff", "--exit-code", commit, "--", *paths],
            cwd=str(REPO_ROOT),
            capture_output=True,
            text=True,
            check=False,
            timeout=15,
        )
        return res.returncode == 0
    except (OSError, subprocess.SubprocessError):
        return False


def _parse_cmake_cache(build_dir: Path) -> dict[str, str]:
    cache = build_dir / "CMakeCache.txt"
    out: dict[str, str] = {}
    if not cache.is_file():
        return out
    for line in cache.read_text(encoding="utf-8", errors="replace").splitlines():
        if not line or line.startswith("#") or line.startswith("//") or "=" not in line:
            continue
        lhs, rhs = line.split("=", 1)
        key = lhs.split(":", 1)[0]
        out[key] = rhs.strip()
    return out


def _extract_cxx_flags(build_dir: Path, cache: dict[str, str]) -> str:
    cc_path = build_dir / "compile_commands.json"
    if cc_path.is_file():
        try:
            entries = json.loads(cc_path.read_text(encoding="utf-8"))
            if isinstance(entries, list) and entries:
                cmd = entries[0].get("command", "")
                flags = re.findall(r"(-O\S+|-std=\S+|-march=\S+|-mcpu=\S+|-DNDEBUG)", cmd)
                if flags:
                    return " ".join(dict.fromkeys(flags))
        except (OSError, json.JSONDecodeError):
            pass
    parts = [cache.get("CMAKE_CXX_FLAGS", ""), cache.get("CMAKE_CXX_FLAGS_RELEASE", "")]
    joined = " ".join(p for p in parts if p).strip()
    return joined or "Release"


def collect_host_env(build_dir: Path) -> dict[str, Any]:
    """Safely capture host hardware, OS, compiler, power, and thermal metadata."""
    env: dict[str, Any] = {
        "platform": platform.platform(),
        "system": platform.system(),
        "release": platform.release(),
        "machine": platform.machine(),
        "python_version": platform.python_version(),
        "ncpu": os.cpu_count(),
    }

    if platform.system() == "Darwin":
        sw_vers = _run_capture(["sw_vers"])
        if sw_vers:
            kv = dict(
                line.split(":", 1) for line in sw_vers.splitlines() if ":" in line
            )
            env["os_version"] = (
                f"{kv.get('ProductName', 'macOS').strip()} "
                f"{kv.get('ProductVersion', '').strip()} "
                f"({kv.get('BuildVersion', '').strip()})"
            ).strip()
        for label, key in [
            ("cpu_brand", "machdep.cpu.brand_string"),
            ("hw_ncpu", "hw.ncpu"),
            ("perf_cores", "hw.perflevel0.physicalcpu"),
            ("eff_cores", "hw.perflevel1.physicalcpu"),
            ("memsize_bytes", "hw.memsize"),
            ("loadavg", "vm.loadavg"),
        ]:
            val = _run_capture(["sysctl", "-n", key])
            if val:
                env[label] = val
        batt = _run_capture(["pmset", "-g", "batt"])
        if batt:
            env["power_info"] = " | ".join(line.strip() for line in batt.splitlines() if line.strip())
        therm = _run_capture(["pmset", "-g", "therm"])
        if therm:
            env["thermal_info"] = " | ".join(line.strip() for line in therm.splitlines() if line.strip())
    else:
        cpuinfo = Path("/proc/cpuinfo")
        if cpuinfo.is_file():
            for line in cpuinfo.read_text(encoding="utf-8", errors="replace").splitlines():
                if line.lower().startswith("model name") and ":" in line:
                    env["cpu_brand"] = line.split(":", 1)[1].strip()
                    break
        loadavg = Path("/proc/loadavg")
        if loadavg.is_file():
            env["loadavg"] = loadavg.read_text(encoding="utf-8", errors="replace").strip()
        env["os_version"] = platform.platform()

    cache = _parse_cmake_cache(build_dir)
    env["build_type"] = cache.get("CMAKE_BUILD_TYPE", "Release")
    cxx = cache.get("CMAKE_CXX_COMPILER", "")
    if cxx:
        comp_ver = _run_capture([cxx, "--version"])
        env["compiler"] = comp_ver.splitlines()[0] if comp_ver else cxx
    else:
        comp_ver = _run_capture(["clang++", "--version"])
        env["compiler"] = comp_ver.splitlines()[0] if comp_ver else "unknown"
    env["cxx_flags"] = _extract_cxx_flags(build_dir, cache)
    env["allocator"] = "system default (malloc/free)"
    env["clock"] = "std::chrono::steady_clock"
    env["affinity"] = "not supported on macOS" if platform.system() == "Darwin" else "default"
    return env


def _resolve_binaries(args: argparse.Namespace) -> tuple[Path, Path, Path]:
    build_dir = Path(args.build_dir)
    if args.bench_bin:
        bench_bin = Path(args.bench_bin)
    elif (build_dir / "benchmarks" / "gojupa_b1_bench").exists():
        bench_bin = build_dir / "benchmarks" / "gojupa_b1_bench"
    else:
        bench_bin = build_dir / "gojupa_b1_bench"
    if args.alloc_bin:
        alloc_bin = Path(args.alloc_bin)
    elif (build_dir / "benchmarks" / "gojupa_b1_alloc").exists():
        alloc_bin = build_dir / "benchmarks" / "gojupa_b1_alloc"
    else:
        alloc_bin = build_dir / "gojupa_b1_alloc"
    return build_dir, bench_bin, alloc_bin


def collect_run_power_thermal_env() -> dict[str, str]:
    """Capture current host power and thermal readings for per-run metadata."""
    extra: dict[str, str] = {}
    if platform.system() == "Darwin":
        batt = _run_capture(["pmset", "-g", "batt"])
        if batt:
            extra["GOJUPA_POWER_INFO"] = " | ".join(
                line.strip() for line in batt.splitlines() if line.strip()
            )
        therm = _run_capture(["pmset", "-g", "therm"])
        if therm:
            extra["GOJUPA_THERMAL_INFO"] = " | ".join(
                line.strip() for line in therm.splitlines() if line.strip()
            )
    else:
        ps = Path("/sys/class/power_supply")
        if ps.is_dir():
            parts = []
            for entry in sorted(ps.iterdir()):
                st = entry / "status"
                if st.is_file():
                    parts.append(f"{entry.name}:{st.read_text(encoding='utf-8').strip()}")
            if parts:
                extra["GOJUPA_POWER_INFO"] = " | ".join(parts)
    return extra


def _run_subprocess(cmd: list[str], extra_env: dict[str, str] | None = None) -> int:
    print("+", " ".join(cmd), flush=True)
    env = None
    if extra_env:
        env = os.environ.copy()
        env.update(extra_env)
    res = subprocess.run(cmd, cwd=str(REPO_ROOT), env=env, check=False)
    return int(res.returncode)


def _write_manifest(
    out_dir: Path,
    *,
    artifact_id: str,
    run_kind: str,
    completeness: str,
    seed: int,
    timed_run_ids: list[str],
    failed_runs: list[dict[str, Any]],
    build_dir: Path,
    config: dict[str, Any],
    expected_cell_count: int = DEFAULT_EXPECTED_CELL_COUNT,
) -> Path:
    harness_commit = _run_capture(["git", "rev-parse", "HEAD"], cwd=REPO_ROOT) or "unknown"
    dirty_out = _run_capture(
        ["git", "status", "--porcelain", "--", "benchmarks/CMakeLists.txt", "benchmarks/src",
         "benchmarks/report", "benchmarks/run_b1.py", "CMakeLists.txt", "CMakePresets.json"],
        cwd=REPO_ROOT,
    )
    harness_dirty = bool(dirty_out)
    prod_matches = check_git_tree_matches(PRODUCTION_BASELINE_COMMIT, ["src/", "tests/"])
    frozen_matches = check_git_tree_matches(
        FROZEN_TEST_COMMIT, ["tests/acceptance/", "tests/support/slice_one_fixture.hpp"]
    )
    val_path = out_dir / "validation.json"
    cell_count = 0
    if val_path.is_file():
        try:
            vdoc = json.loads(val_path.read_text(encoding="utf-8"))
            cell_count = len(vdoc.get("cells", []))
        except json.JSONDecodeError:
            cell_count = 0

    exclusions = list(BASE_EXCLUSIONS)
    if run_kind == "pilot":
        exclusions.append(PILOT_ONLY_EXCLUSION)

    manifest: dict[str, Any] = {
        "artifact_id": artifact_id,
        "schema_version": SCHEMA_VERSION,
        "run_kind": run_kind,
        "completeness": completeness,
        "generator_version": EXPECTED_GENERATOR_VERSION,
        "seed": seed,
        "production_baseline_commit": PRODUCTION_BASELINE_COMMIT,
        "harness_commit": harness_commit,
        "harness_dirty": harness_dirty,
        "production_tree_matches": prod_matches,
        "src_sha256": compute_src_sha256(),
        "frozen_tests_match": frozen_matches,
        "cell_count": cell_count,
        "expected_cell_count": expected_cell_count,
        "timed_run_ids": timed_run_ids,
        "failed_runs": failed_runs,
        "alloc_run_file": "allocations.json",
        "validation_file": "validation.json",
        "host_env": collect_host_env(build_dir),
        "exclusions": exclusions,
        "config": config,
    }
    path = out_dir / "manifest.json"
    path.write_text(json.dumps(manifest, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    return path


def cmd_validate(args: argparse.Namespace) -> int:
    _build_dir, bench_bin, _alloc_bin = _resolve_binaries(args)
    out_dir = Path(args.out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)
    cmd = [str(bench_bin), "--mode=validate", f"--seed={args.seed}", f"--out-dir={out_dir}"]
    return _run_subprocess(cmd)


def cmd_run_alloc(args: argparse.Namespace) -> int:
    _build_dir, _bench_bin, alloc_bin = _resolve_binaries(args)
    out_dir = Path(args.out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)
    cmd = [str(alloc_bin), f"--seed={args.seed}", f"--out-dir={out_dir}"]
    return _run_subprocess(cmd)


def cmd_run_timed(args: argparse.Namespace) -> int:
    _build_dir, bench_bin, _alloc_bin = _resolve_binaries(args)
    out_dir = Path(args.out_dir)
    runs_dir = out_dir / "runs"
    runs_dir.mkdir(parents=True, exist_ok=True)
    cmd = [
        str(bench_bin),
        "--mode=timed",
        f"--seed={args.seed}",
        f"--samples={args.samples}",
        f"--batch-samples={args.batch_samples}",
        f"--warmup={args.warmup}",
        f"--sustained-seconds={args.sustained_seconds}",
        f"--sustained-batches={args.sustained_batches}",
        f"--run-id={args.run_id}",
        f"--run-index={args.run_index}",
        f"--out-dir={runs_dir}",
        "--companion-batches",
    ]
    if args.sweep_samples is not None:
        cmd.append(f"--sweep-samples={args.sweep_samples}")
    return _run_subprocess(cmd, extra_env=collect_run_power_thermal_env())


def cmd_write_manifest(args: argparse.Namespace) -> int:
    run_dir = Path(args.run_dir)
    build_dir = Path(args.build_dir)
    expected_run_ids = [r.strip() for r in args.expected_run_ids.split(",") if r.strip()]
    if not expected_run_ids:
        print("ERROR: --expected-run-ids must list at least one run ID", file=sys.stderr)
        return 1
    if len(set(expected_run_ids)) != len(expected_run_ids):
        print("ERROR: --expected-run-ids contains duplicates", file=sys.stderr)
        return 1

    val_path = run_dir / "validation.json"
    alloc_path = run_dir / "allocations.json"
    if not val_path.is_file():
        print(f"ERROR: missing required {val_path}", file=sys.stderr)
        return 1
    if not alloc_path.is_file():
        print(f"ERROR: missing required {alloc_path}", file=sys.stderr)
        return 1

    try:
        vdoc = json.loads(val_path.read_text(encoding="utf-8"))
        adoc = json.loads(alloc_path.read_text(encoding="utf-8"))
    except json.JSONDecodeError as exc:
        print(f"ERROR: malformed JSON in validation/allocations: {exc}", file=sys.stderr)
        return 1

    if vdoc.get("schema_version") != SCHEMA_VERSION or adoc.get("schema_version") != SCHEMA_VERSION:
        print("ERROR: schema_version mismatch in validation.json or allocations.json", file=sys.stderr)
        return 1
    if "seed" in vdoc and int(vdoc["seed"]) != args.seed:
        print(
            f"ERROR: validation.json seed={vdoc['seed']} does not match --seed {args.seed}",
            file=sys.stderr,
        )
        return 1

    val_passed = vdoc.get("passed") is True
    val_cell_count = len(vdoc.get("cells", []))
    controls_ok = bool(adoc.get("controls")) and all(
        c.get("passed") is True for c in adoc.get("controls", [])
    )

    runs_dir = run_dir / "runs"
    timed_ids: list[str] = []
    failed_runs: list[dict[str, Any]] = []
    timed_metadata = []
    observed_configs: list[dict[str, Any]] = []

    for rid in expected_run_ids:
        meta_path = runs_dir / f"{rid}.meta.json"
        csv_path = runs_dir / f"{rid}.samples.csv"
        batches_path = runs_dir / f"{rid}.batches.json"
        missing_files = [
            p.name for p in (meta_path, csv_path, batches_path) if not p.is_file()
        ]
        if missing_files:
            failed_runs.append({"run_id": rid, "reason": f"missing {', '.join(missing_files)}"})
            continue
        try:
            mdoc = json.loads(meta_path.read_text(encoding="utf-8"))
        except json.JSONDecodeError as exc:
            failed_runs.append({"run_id": rid, "reason": f"malformed meta.json: {exc}"})
            continue
        if mdoc.get("schema_version") != SCHEMA_VERSION:
            failed_runs.append({"run_id": rid, "reason": "incompatible schema_version"})
            continue
        if mdoc.get("run_id") != rid:
            failed_runs.append({"run_id": rid, "reason": f"run_id mismatch: {mdoc.get('run_id')!r}"})
            continue
        if "seed" in mdoc and int(mdoc["seed"]) != args.seed:
            failed_runs.append({"run_id": rid, "reason": f"seed mismatch: {mdoc.get('seed')!r}"})
            continue
        if mdoc.get("status") != "ok":
            failed_runs.append({"run_id": rid, "reason": f"status={mdoc.get('status')!r}"})
            continue
        if isinstance(mdoc.get("config"), dict):
            observed_configs.append(mdoc["config"])
        timed_metadata.append(mdoc)
        timed_ids.append(rid)

    if not timed_ids:
        print("ERROR: no valid timed runs found for manifest", file=sys.stderr)
        return 1

    if observed_configs:
        first_cfg = observed_configs[0]
        for idx, cfg_item in enumerate(observed_configs[1:], start=2):
            if cfg_item != first_cfg:
                print(
                    f"ERROR: run #{idx} config differs from first run config: {cfg_item} != {first_cfg}",
                    file=sys.stderr,
                )
                return 1
        config: dict[str, Any] = dict(first_cfg)
        config["runs"] = len(expected_run_ids)
    else:
        config = {"runs": len(expected_run_ids)}

    expected_cell_count = args.expected_cell_count
    is_complete = (
        not failed_runs
        and val_passed
        and controls_ok
        and val_cell_count >= expected_cell_count
    )
    if not is_complete and not args.allow_partial:
        reasons: list[str] = []
        if failed_runs:
            reasons.append(f"failed/missing runs={failed_runs}")
        if not val_passed:
            reasons.append("validation.json passed=false")
        if not controls_ok:
            reasons.append("allocation self-controls failed")
        if val_cell_count < expected_cell_count:
            reasons.append(f"cell_count={val_cell_count} < expected={expected_cell_count}")
        print(
            "ERROR: campaign is incomplete (" + "; ".join(reasons) + "). "
            "Pass --allow-partial to emit a partial manifest explicitly.",
            file=sys.stderr,
        )
        return 2

    completeness = "complete" if is_complete else "partial"
    if args.run_kind == "full":
        try:
            validate_full_campaign(args.seed, completeness, expected_cell_count, vdoc, adoc,
                                   timed_metadata)
        except ValidationError as exc:
            print(f"ERROR: {exc}", file=sys.stderr)
            return 2
    artifact_id = args.artifact_id or f"gojupa-b1-{args.run_kind}-seed{args.seed}"
    manifest_path = _write_manifest(
        run_dir,
        artifact_id=artifact_id,
        run_kind=args.run_kind,
        completeness=completeness,
        seed=args.seed,
        timed_run_ids=timed_ids,
        failed_runs=failed_runs,
        build_dir=build_dir,
        config=config,
        expected_cell_count=expected_cell_count,
    )
    print(
        f"wrote manifest: {manifest_path} "
        f"(run_kind={args.run_kind}, completeness={completeness}, runs={len(timed_ids)}/{len(expected_run_ids)})"
    )
    return 0


def cmd_report(args: argparse.Namespace) -> int:
    run_dir = Path(args.run_dir)
    out_dir = Path(args.out_dir) if args.out_dir else run_dir
    outputs = generate_reports(run_dir, out_dir)
    for key, path in outputs.items():
        print(f"wrote {key}: {path} ({path.stat().st_size / 1024.0:.1f} KiB)")
    return 0


def cmd_print_b13_commands(args: argparse.Namespace) -> int:
    print(f"# Resumable B1.3 full-campaign commands (seed={args.seed}, out={args.out_dir})")
    for line in build_b13_resumable_commands(out_dir=args.out_dir, seed=args.seed):
        print(line)
    return 0


def cmd_pilot(args: argparse.Namespace) -> int:
    build_dir, bench_bin, alloc_bin = _resolve_binaries(args)
    out_dir = Path(args.out_dir)
    runs_dir = out_dir / "runs"
    runs_dir.mkdir(parents=True, exist_ok=True)

    # 1. Validate first (stop immediately on mismatch).
    rc = _run_subprocess(
        [str(bench_bin), "--mode=validate", f"--seed={args.seed}", f"--out-dir={out_dir}"]
    )
    if rc != 0:
        print(f"ERROR: validation failed with exit code {rc}", file=sys.stderr)
        return rc

    # 2. Separate allocation instrumentation run (stop on failed control / D080 violation).
    rc = _run_subprocess(
        [str(alloc_bin), f"--seed={args.seed}", f"--out-dir={out_dir}"]
    )
    if rc != 0:
        print(f"ERROR: allocation instrumentation failed with exit code {rc}", file=sys.stderr)
        return rc

    # 3. Three independent timed subprocesses.
    timed_ids: list[str] = []
    failed_runs: list[dict[str, Any]] = []
    for idx in range(1, args.runs + 1):
        rid = f"pilot-r{idx}"
        cmd = [
            str(bench_bin),
            "--mode=timed",
            f"--seed={args.seed}",
            f"--samples={args.samples}",
            f"--batch-samples={args.batch_samples}",
            f"--warmup={args.warmup}",
            f"--sustained-seconds={args.sustained_seconds}",
            f"--sustained-batches={args.sustained_batches}",
            f"--run-id={rid}",
            f"--run-index={idx}",
            f"--out-dir={runs_dir}",
            "--companion-batches",
        ]
        rc = _run_subprocess(cmd, extra_env=collect_run_power_thermal_env())
        if rc == 0:
            timed_ids.append(rid)
        else:
            failed_runs.append({"run_id": rid, "run_index": idx, "exit_code": rc})
            print(f"WARNING: timed run {rid} failed with exit code {rc}", file=sys.stderr)

    if not timed_ids:
        print("ERROR: all timed runs failed", file=sys.stderr)
        return 1

    completeness = "complete" if not failed_runs else "partial"
    config = {
        "runs": args.runs,
        "samples": args.samples,
        "batch_samples": args.batch_samples,
        "warmup": args.warmup,
        "sustained_seconds": args.sustained_seconds,
        "sustained_batches": args.sustained_batches,
        "companion_batches": True,
    }
    _write_manifest(
        out_dir,
        artifact_id=f"gojupa-b1-pilot-seed{args.seed}",
        run_kind="pilot",
        completeness=completeness,
        seed=args.seed,
        timed_run_ids=timed_ids,
        failed_runs=failed_runs,
        build_dir=build_dir,
        config=config,
    )

    outputs = generate_reports(out_dir, out_dir)
    for key, path in outputs.items():
        print(f"wrote {key}: {path} ({path.stat().st_size / 1024.0:.1f} KiB)")

    summary = build_summary(out_dir)
    ce = summary["b13_cost_estimate"]
    print("\n--- B1.3 Full Campaign Cost Estimate (from pilot) ---")
    print(
        f"Est. total wall-clock (this host, with {ce['b13_companion_cells']} companion cells): "
        f"{ce['estimated_total_minutes']} min ({ce['estimated_run_minutes']} min/run)"
    )
    print(
        f"Est. total wall-clock (1 ns ref host, primary only): "
        f"{ce['estimated_primary_only_total_minutes']} min ({ce['estimated_primary_only_run_minutes']} min/run)"
    )
    print(
        f"Total raw samples:     {ce['b13_total_samples']:,} "
        f"(primary {ce['b13_primary_only_total_samples']:,} + companion {ce['b13_total_samples'] - ce['b13_primary_only_total_samples']:,})"
    )
    print(
        f"Est. raw CSV size:     {ce['estimated_raw_csv_mb']} MiB "
        f"(primary only: {ce['estimated_primary_only_raw_csv_mb']} MiB)"
    )
    print("\nResumable B1.3 commands:")
    for cmd_line in ce["resumable_commands"]:
        print("  " + cmd_line)
    return 0 if not failed_runs else 2


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description="Gojupa B1 benchmark orchestrator")
    parser.add_argument("--build-dir", default=str(DEFAULT_BUILD_DIR))
    parser.add_argument("--bench-bin", default=None)
    parser.add_argument("--alloc-bin", default=None)

    sub = parser.add_subparsers(dest="command", required=True)

    p_val = sub.add_parser("validate", help="Run oracle validation checks")
    p_val.add_argument("--seed", type=int, default=42)
    p_val.add_argument("--out-dir", required=True)
    p_val.set_defaults(func=cmd_validate)

    p_alloc = sub.add_parser("run-alloc", help="Run separate allocation instrumentation binary")
    p_alloc.add_argument("--seed", type=int, default=42)
    p_alloc.add_argument("--out-dir", required=True)
    p_alloc.set_defaults(func=cmd_run_alloc)

    p_timed = sub.add_parser("run-timed", help="Run one independent timed process")
    p_timed.add_argument("--run-id", required=True)
    p_timed.add_argument("--run-index", type=int, required=True)
    p_timed.add_argument("--seed", type=int, default=42)
    p_timed.add_argument("--samples", type=int, default=2000)
    p_timed.add_argument("--sweep-samples", type=int, default=None)
    p_timed.add_argument("--batch-samples", type=int, default=200)
    p_timed.add_argument("--warmup", type=int, default=1000)
    p_timed.add_argument("--sustained-seconds", type=float, default=0.5)
    p_timed.add_argument("--sustained-batches", type=int, default=3)
    p_timed.add_argument("--out-dir", required=True)
    p_timed.set_defaults(func=cmd_run_timed)

    p_pilot = sub.add_parser("pilot", help="Run validate + alloc + 3 timed pilot runs + report")
    p_pilot.add_argument("--seed", type=int, default=42)
    p_pilot.add_argument("--runs", type=int, default=3)
    p_pilot.add_argument("--samples", type=int, default=2000)
    p_pilot.add_argument("--batch-samples", type=int, default=200)
    p_pilot.add_argument("--warmup", type=int, default=1000)
    p_pilot.add_argument("--sustained-seconds", type=float, default=0.5)
    p_pilot.add_argument("--sustained-batches", type=int, default=3)
    p_pilot.add_argument("--out-dir", required=True)
    p_pilot.set_defaults(func=cmd_pilot)

    p_man = sub.add_parser(
        "write-manifest",
        help="Inspect completed validation, alloc, and timed runs and write manifest.json",
    )
    p_man.add_argument("--run-dir", required=True)
    p_man.add_argument("--run-kind", choices=["pilot", "full"], default="full")
    p_man.add_argument("--seed", type=int, default=42)
    p_man.add_argument(
        "--expected-run-ids",
        required=True,
        help="Comma-separated list of expected timed run IDs (e.g. b13-r1,b13-r2,b13-r3,b13-r4,b13-r5)",
    )
    p_man.add_argument("--artifact-id", default=None)
    p_man.add_argument("--expected-cell-count", type=int, default=DEFAULT_EXPECTED_CELL_COUNT)
    p_man.add_argument(
        "--allow-partial",
        action="store_true",
        help="Explicitly allow writing a partial manifest if any expected run or check is missing/failed",
    )
    p_man.set_defaults(func=cmd_write_manifest)

    p_rep = sub.add_parser("report", help="Regenerate reports strictly from saved run directory")
    p_rep.add_argument("--run-dir", required=True)
    p_rep.add_argument("--out-dir", default=None)
    p_rep.set_defaults(func=cmd_report)

    p_b13 = sub.add_parser("print-b13-commands", help="Print resumable B1.3 full-campaign commands")
    p_b13.add_argument("--seed", type=int, default=42)
    p_b13.add_argument("--out-dir", default="artifacts/b1-3")
    p_b13.set_defaults(func=cmd_print_b13_commands)

    return parser


def main(argv: list[str] | None = None) -> int:
    parser = build_parser()
    args = parser.parse_args(argv)
    return int(args.func(args))


if __name__ == "__main__":
    sys.exit(main())
