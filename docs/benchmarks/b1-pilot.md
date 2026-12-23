# B1.2 Pilot Report · Gojupa Market

[Public revisions for the original benchmark IDs](../README.md#reading-the-history)

> **PILOT ONLY — NOT THE B1.3 BASELINE.**
> This report documents the B1.1 frozen contract and B1.2 pilot execution to validate harness integrity, independent oracle checks, allocation controls, D080 compliance, statistical gating, and offline visual fidelity. **Do not make production optimization decisions solely from this pilot.**

## Deliverable Artifacts

- Frozen B1.1 contract: [b1-contract.md](../specifications/b1-contract.md)
- Parent B1 specification: [benchmark-baseline.md](../specifications/benchmark-baseline.md)
- Curated pilot outputs (tracked in Git; raw CSVs and `*.batches.json` stay in gitignored `build/b1-pilot/`):
  - [manifest.json](../../benchmarks/pilot/manifest.json) (2.6 KiB)
  - [summary.json](../../benchmarks/pilot/summary.json) (1.4 MiB)
  - [overview.svg](../../benchmarks/pilot/overview.svg) (30.5 KiB)
  - [report.html](../../benchmarks/pilot/report.html) (1.44 MiB — 100% offline, self-contained, zero external scripts/CSS/fonts/CDNs)

## Environment & Integrity

- **Production baseline commit:** `4877175af5ba3b053b3c92987b62d76e62effa6f` (`src/` and `tests/` diff empty; `src_sha256`: `d31aab597dbc2dffcfe355044d97d10140a75f9cc961aa8fdfdd382055e4bc32`)
- **Frozen acceptance tests:** `5d4256786222e2c62def3df747475bbd3fce9ee9` (diff empty)
- **Committed harness SHA:** `14e96c7089c6555cdb3ac9ab71e014da076b4596` (`harness_dirty: false`)
- **Host:** Apple M1 Pro (8 cores: 6P/2E), 16 GiB RAM, macOS 15.7.7 (`24G720`), `arm64`
- **Compiler & flags:** Apple clang 17.0.0 (`clang-1700.6.4.2`), `-O3 -DNDEBUG -std=c++2b`
- **Clock:** `std::chrono::steady_clock`, empirical resolution `41 ns` (`5x` gate = `205 ns`), empty overhead `p50=0 ns, p95=42 ns`
- **Power / thermal / load (captured per run via `GOJUPA_POWER_INFO` / `GOJUPA_THERMAL_INFO`):** Battery Power (80%, discharging), no CPU affinity support on macOS, no thermal warning recorded.
- **Run durations & canary drift (`q2_sweep_grid__book__exact__buy__F=16_L=4`, 500 samples):**
  - `pilot-r1`: `38.11s`, canary drift `0.30%` (`114` companion cells, `452,603` CSV rows)
  - `pilot-r2`: `35.19s`, canary drift `0.00%` (`114` companion cells, `452,603` CSV rows)
  - `pilot-r3`: `35.27s`, canary drift `0.30%` (`113` companion cells, `452,403` CSV rows)

## Validation, Controls & D080 Results

- **Pre-timing oracle validation:** `278 / 278` cells passed (`validation.json`).
- **Genuine post-batch digest verification:** All `14,011` batch records per run passed (`digest_ok=true`, `counts_ok=true`) with observed structural work digests computed independently from actual engine outputs (never copied from expected digests). Every run's `batches.json` is mandatory and verified against `meta.json` `batch_verifications_total`.
- **Separate allocation binary (`gojupa_b1_alloc`):**
  - Self-controls: **`5 / 5 passed`** (`zero_work`, `positive_ordinary`, `positive_array`, `positive_aligned`, `positive_sized_delete` with `sized_delete_calls=1`) plus D080 negative control caught.
  - D080 compliance: **`43 / 43` ladder read + match cells passed** across both isolated `single_op` AND multi-op `d080_steady_trace` runs (`321` total records, `d080_passed=true`, `0` violations; frees reported separately).
- **Resolution gate & percentile suppression:** `114 / 278` cells marked `resolution_limited` on the `41 ns` clock (`p50 < 205 ns` or `zero_tick_fraction > 0.01`) and surfaced via companion `batched_mean` (never mixed onto `p50` sweep heatmaps). At `2,000` samples/cell/run, `p50` and `p95` are supported; `p99` (`n >= 10,000`) and `p99.9` (`n >= 100,000`) are explicitly suppressed.
- **Regeneration & plot-to-raw fidelity:** `verify_fidelity.py` passed with byte-for-byte identical regeneration (`build/b1-pilot` vs `build/b1-pilot-regen`), `node --check` passed on inline JS, zero external URLs confirmed, dual-mode D080 verified, CSV contiguity & `meta.json` `sample_count`/`companion_sample_count` parity verified, all mandatory `batches.json` records verified, and `overview.svg` sustained throughput matched `summary.json`.
- **Offline visual QA (`html_preview`):** Verified `report.html` at `1280px` desktop and `390px` mobile plus `overview.svg` at `1240px`; `consoleMessages: []`, readable scrollable mobile SVG charts, zero axis-label overlap, and clean `RES` dashed sweep preview cells.
- **Reduced-workload resumable campaign pipeline verification (NOT B1.3):** Executed the exact documented resumable sequence (`validate` → `run-alloc` → `run-timed` ×2 with `--samples 200 --sweep-samples 300 --batch-samples 20 --warmup 50 --sustained-seconds 0.1 --sustained-batches 2` → `write-manifest --run-kind full` → `report` → regen `report` → `verify_fidelity.py`) into `build/b1-campaign-smoke`, confirming `completeness=complete`, byte-for-byte identical regeneration, and live rejection of 3 tamper scenarios (1 removed CSV row, 1 deleted `batches.json`, and both combined).

## PR #13 Independent Review Findings & Resolutions

1. **Documented B1.3 commands did not produce `manifest.json` (Confirmed & Fixed):**
   - Added an idempotent `write-manifest` subcommand to `benchmarks/run_b1.py` that inspects `validation.json`, `allocations.json`, and all expected `runs/<rid>.{meta.json,samples.csv,batches.json}`, reconstructs `config` from `<rid>.meta.json`, omits the pilot-only exclusion when `run_kind == "full"`, and rejects incomplete campaigns unless `--allow-partial` is explicitly passed.
   - Kept `report` strictly read-only so missing `manifest.json` stays a hard `ValidationError`.
   - Unified `build_b13_resumable_commands()` across `run_b1.py print-b13-commands`, `summary.json`, `report.html`, and this document so `write-manifest` always precedes `report`.
2. **Removed raw CSV observation + deleted `batches.json` still generated a `"complete"` report (Confirmed & Fixed):**
   - Tightened `load_and_validate_run_dir()` in `benchmarks/report/stats.py` and `verify_fidelity.py` to enforce unique, contiguous `0..N-1` `sample_idx` ordering, exact CSV row-count and `batch_size` parity with `meta.json` (`sample_count`, `companion_sample_count`, and run `config`), mandatory presence of `runs/<rid>.batches.json` for every timed run, full digest/count validation of every batch record, per-cell `batch_verifications_total` parity, and `validation["passed"] == True` + passing allocation self-controls on `"complete"` datasets.
3. **Campaign estimator undercounted work when individual measurements and companion batches are both collected (Confirmed & Refined):**
   - Root cause: `_estimate_b13_cost()` previously classified cells by `effective_mode` instead of planned C++ `measurement_mode` and scaled a single lumped `cell_wall_sec`. On the `41 ns` macOS clock, `102` resolution-limited non-sweep `single_op` cells were misclassified into `batched_mean`, undercounting total B1.3 CSV rows by `5,130,000` (`41,727,525` vs actual `46,857,525`). Conversely, scaling the lumped `cell_wall_sec` of the `12` resolution-limited sweep cells (dominated by companion-batch book reseeding) by `50×` instead of `2.5×` had inflated the old wall-clock projection (`38.8 min` vs `9.56 min` actual on this host).
   - Fix: Instrumented `benchmarks/src/b1_runner.hpp` to emit per-cell `warmup_wall_sec`, `primary_wall_sec`, `companion_wall_sec`, `companion_sample_count`, and run-level `config` outside every timed measurement loop. Updated `_estimate_b13_cost()` to classify by planned `measurement_mode`, scale each phase independently, add empirical fixed per-run overhead (`duration_sec - sum(cell_wall_sec)`), and report both this-host (with companion batches) and 1 ns reference-host (primary only) projections.

## Headline Pilot Observations (Preliminary — Not Baseline Claims)

- **Sustained balanced cycle** (`66` subs, `64` execs, `128` fills, `64` trades, `72` depth updates, including `sink.clear()` once/cycle; separate from single-op latency): median **`11,684,670 sub/s`** (`[11,651,903, 11,745,624]`), **`11,330,589 exec/s`** (`[11,298,815, 11,389,696]`), **`5,648 ns/cycle`** (`[5,619, 5,664]`).
- **Q1 (Price storage — Investigate):** `exchange insert new−existing (P=256, sell): +319.0 ns [+307.3, +358.6]` (batch mean, warm in-place FIFO turnover resets on both variants).
- **Q2 (Fills vs distinct prices — Investigate):** `exchange sweep F=64 L=64−L=1 (sell, exact): +5,000.0 ns [+5,000.0, +5,000.0]` (`p50`).
- **Q3 (Reusable buffers — Investigate):** `exchange growing−warmed (F=64, L=16, buy): +875.0 ns [+875.0, +917.0]` (private capacities marked `"unknown"`).
- **Q4 (Owner routing — Weak / Inconclusive):** `routing_partial_hit remote=1024−0 (buy): +0.1 ns [-0.1, +0.2]` (cache footprint confounder applies).
- **Q5 (Observation overhead — Investigate):** `exchange_snapshot_create N=4096−N=64 (sell): +21,250.0 ns [+21,084.0, +21,291.0]` (`p50`; kept outside submission timing).
- **Q6 (D080 — No issue):** `43 / 43` ladder read and match cells at `0` new allocations/op in both `single_op` and `d080_steady_trace`.

## Estimated B1.3 Full Campaign Cost

Derived empirically from the revalidated pilot using split per-cell phase timings (`warmup_wall_sec`, `primary_wall_sec`, `companion_wall_sec`) plus empirical fixed per-run overhead (`4.43s/run`) across planned C++ buckets (`80` sweep × `100,000`, `128` other `single_op` × `10,000`, `69` native `batched_mean` × `500`, `1` sustained × `5 × 1.0s`, plus `114` companion cells × `500` on this `41 ns` host):

- **Estimated wall-clock (this `41 ns` host, with `114` companion cells):** **`9.56 min`** (`1.86 min/run` × `5` runs + ~15s validate/alloc; per-run breakdown: `37.34s` primary + `69.47s` companion + `0.54s` warmup + `4.43s` fixed overhead)
- **Estimated wall-clock (1 ns reference host, primary only / no companion fallback):** **`3.78 min`** (`0.71 min/run` × `5` runs + ~15s validate/alloc)
- **Total raw CSV rows (5 runs):** **`46,857,525`** (`9,371,505/run` = `9,314,505` primary + `57,000` companion; `46,572,525` primary-only on a 1 ns host)
- **Estimated raw CSV size:** **`3,852.5 MiB`** (`~3.76 GiB` at `86.2 B/row`; `3,829.1 MiB` primary-only)

Resumable commands:

```sh
python3 benchmarks/run_b1.py validate --seed 42 --out-dir artifacts/b1-3
python3 benchmarks/run_b1.py run-alloc --seed 42 --out-dir artifacts/b1-3
python3 benchmarks/run_b1.py run-timed --run-id b13-r1 --run-index 1 --seed 42 --samples 10000 --sweep-samples 100000 --batch-samples 500 --warmup 1000 --sustained-seconds 1.0 --sustained-batches 5 --out-dir artifacts/b1-3
python3 benchmarks/run_b1.py run-timed --run-id b13-r2 --run-index 2 --seed 42 --samples 10000 --sweep-samples 100000 --batch-samples 500 --warmup 1000 --sustained-seconds 1.0 --sustained-batches 5 --out-dir artifacts/b1-3
python3 benchmarks/run_b1.py run-timed --run-id b13-r3 --run-index 3 --seed 42 --samples 10000 --sweep-samples 100000 --batch-samples 500 --warmup 1000 --sustained-seconds 1.0 --sustained-batches 5 --out-dir artifacts/b1-3
python3 benchmarks/run_b1.py run-timed --run-id b13-r4 --run-index 4 --seed 42 --samples 10000 --sweep-samples 100000 --batch-samples 500 --warmup 1000 --sustained-seconds 1.0 --sustained-batches 5 --out-dir artifacts/b1-3
python3 benchmarks/run_b1.py run-timed --run-id b13-r5 --run-index 5 --seed 42 --samples 10000 --sweep-samples 100000 --batch-samples 500 --warmup 1000 --sustained-seconds 1.0 --sustained-batches 5 --out-dir artifacts/b1-3
python3 benchmarks/run_b1.py write-manifest --run-dir artifacts/b1-3 --run-kind full --seed 42 --expected-run-ids b13-r1,b13-r2,b13-r3,b13-r4,b13-r5
python3 benchmarks/run_b1.py report --run-dir artifacts/b1-3 --out-dir artifacts/b1-3
```

## Known Limitations & Remaining Risks

1. **Pilot host conditions:** Battery power (discharging), non-zero background load, no CPU pinning on macOS, and coarse `41 ns` `steady_clock` (triggering `113`–`114 / 278` resolution-limited cells across runs). Execute B1.3 on a dedicated quiet AC-powered host (Linux preferred for 1 ns monotonic clock).
2. **Tail sample budget:** Pilot `n=2,000` suppresses `p99` and `p99.9`.
3. **CSV I/O scaling in B1.3:** The wall-clock estimator treats fixed per-run overhead (`4.43s`) as constant, whereas writing `~3.76 GiB` of CSV across 5 runs (`~770 MiB/run`) will add a few seconds of buffered disk flush per run on slow storage.
4. **Companion-batch verification granularity:** Companion `batched_mean` executions verify return counts/public event counts on every batch and roll into the cell's `single_op` `BatchRecord` (`counts_ok`), rather than emitting a separate `BatchRecord` per companion batch (avoiding ~22.8k extra JSON records/run).
5. **Unobserved allocators & private capacities:** Direct `malloc`/`calloc`/`realloc`/`free`, `mmap`/`munmap`, and OS page faults are outside global `operator new`/`delete` coverage; private `Exchange`/`RecordingEventSink` capacities and hash bucket counts remain `"unknown"`.
6. **B1.3 NOT executed:** Only the B1.2 pilot and a reduced-workload campaign pipeline smoke run were executed; production code was not modified or optimized.
