# B1.3 Full Baseline Report · Gojupa Market

[Public revisions for the original benchmark IDs](../README.md#reading-the-history)

**Status:** Complete B1.3 baseline campaign (`run_kind: "full"`, `completeness: "complete"`, `5/5` runs).
**Parent specification:** [B1 · What makes an order expensive?](../specifications/benchmark-baseline.md)
**Frozen contract:** [B1.1 Frozen Benchmark Contract](../specifications/b1-contract.md)
**Operation-cost reference:** [Slice 1 · Operation costs](../architecture/operation-costs.md)
**Pilot reference:** [B1.2 Pilot Report](b1-pilot.md)

![Gojupa B1.3 Benchmark Overview](../../benchmarks/b1-3/overview.svg)

---

## 1. Deliverable Artifacts

- **Curated outputs (tracked in Git under `benchmarks/b1-3/`):**
  - [manifest.json](../../benchmarks/b1-3/manifest.json) (`2.5 KiB`) — provenance, host environment, config, exclusions, and commit hashes
  - [summary.json](../../benchmarks/b1-3/summary.json) (`2.0 MiB`) — complete machine-readable statistics, run spreads, paired deltas, CCDF/time-order payloads, D080 matrix, and decision verdicts
  - [overview.svg](../../benchmarks/b1-3/overview.svg) (`32.9 KiB`) — publication-grade standalone overview chart
  - [report.html](../../benchmarks/b1-3/report.html) (`2.1 MiB`) — 100% offline, self-contained interactive dashboard (Overview, Sweep Explorer, Tail Explorer, Memory, Reproduction; zero external URLs/scripts/fonts)
- **Preserved local raw dataset (gitignored in `build/b1-3/`):**
  - `validation.json` (`265 KiB`), `allocations.json` (`136 KiB`), `runs/b13-r{1..5}.meta.json` (`338 KiB` each), `runs/b13-r{1..5}.batches.json` (`9.1 MiB` each; `173,565` batch verification records), `runs/b13-r{1..5}.samples.csv` (`3,462.0 MiB` / `3.38 GiB` total; **`46,857,025`** raw integer observations).

---

## 2. Campaign Environment, Completeness & Stability

### Baseline Integrity
- **Production baseline commit:** `4877175af5ba3b053b3c92987b62d76e62effa6f` (`git diff --exit-code 4877175 -- src/ tests/` empty; `src/*.hpp` SHA-256: `d31aab597dbc2dffcfe355044d97d10140a75f9cc961aa8fdfdd382055e4bc32`).
- **Frozen acceptance tests:** `5d4256786222e2c62def3df747475bbd3fce9ee9` (`git diff` empty).
- **Measurement harness commit:** `958dc62a4c5e83c14e9f388c9cfda2504302c725` (`harness_dirty: false` during all five timed runs, oracle validation, allocation run, and `write-manifest`).
- **Post-measurement reporting note:** No C++ binary or raw measurement file in `build/b1-3/` was re-run or modified after capture. `benchmarks/report/stats.py` and `benchmarks/report/verify_fidelity.py` were updated after capture to stream one run at a time into compact `array('q')` buffers (reducing peak report RAM from >4.5 GiB swap thrashing to `148 MiB` while proving byte-for-byte identical output on the B1.2 pilot), and `benchmarks/report/svg_overview.py` was updated so `run_kind == "full"` renders the `GOJUPA / B1.3 BENCHMARK` header kicker.

### Reference Host & Disclosure
- **Hardware:** Apple M1 Pro (8 cores: 6 performance / 2 efficiency), 16 GiB RAM, `arm64`.
- **OS & Compiler:** macOS 15.7.7 (`24G720`), Apple clang 17.0.0 (`clang-1700.6.4.2`), `-O3 -DNDEBUG -std=c++2b`, system default allocator (`malloc`/`free`).
- **Clock:** `std::chrono::steady_clock`, empirical resolution **`41 ns`** (`5×` resolution gate = **`205 ns`**), empty timing overhead `p50 = 0 ns`, `p95 = 42 ns`.
- **Power / Thermal / Affinity / Load:** All 5 runs executed sequentially with zero concurrent agent activity, no CPU affinity support on macOS, no thermal/performance warnings recorded (`pmset -g therm`), and **Battery Power** (`67%` discharging at preflight, recorded in every run's `meta.json`). Non-zero desktop background load was present (1-min loadavg `2.96 → 1.38` declining across the campaign).

### Per-Run Completeness & Stability

Budget per run: `samples = 10,000`, `sweep_samples = 100,000`, `batch_samples = 500`, `warmup = 1,000`, `sustained_seconds = 1.5` (50% headroom above the enforced 1.0 s floor), `sustained_batches = 5`, `companion_batches = true`, `seed = 42`, `order_seed = 42 + run_index`.

| Run | Duration | Raw CSV Rows | CSV Size | Companion Cells | Verified Batches | Canary Start → End (Drift) | Sustained Batch Range | Load Avg (1m) |
| --- | ---: | ---: | ---: | ---: | ---: | --- | --- | --- |
| `b13-r1` | `119.76s` | `9,371,505` | `692.7 MiB` | `114` | `34,713` | `375 → 417 ns (+11.20%)` | `1,501.0–1,505.1 ms` | `2.96 → 1.85` |
| `b13-r2` | `116.35s` | `9,371,005` | `692.4 MiB` | `113` | `34,713` | `334 → 333 ns (-0.30%)` | `1,500.3–1,503.2 ms` | `1.85 → 1.34` |
| `b13-r3` | `116.61s` | `9,371,505` | `692.3 MiB` | `114` | `34,713` | `334 → 333 ns (-0.30%)` | `1,508.4–1,516.9 ms` | `1.34 → 1.76` |
| `b13-r4` | `117.50s` | `9,371,505` | `692.3 MiB` | `114` | `34,713` | `333 → 333 ns (+0.00%)` | `1,492.4–1,493.7 ms` | `1.76 → 1.64` |
| `b13-r5` | `116.86s` | `9,371,505` | `692.3 MiB` | `114` | `34,713` | `334 → 333 ns (-0.30%)` | `1,495.5–1,502.8 ms` | `1.64 → 1.38` |
| **Total** | **`9m 47s`** | **`46,857,025`** | **`3,462.0 MiB`** | **`114` union** | **`173,565`** | **4/5 runs within `±0.30%`** | **25/25 batches `≥ 1.49 s`** | — |

- **Stability assessment:** `b13-r2` through `b13-r5` are extraordinarily tight (`116.35–117.50s`, canary drift `-0.30%` to `0.00%`, sustained throughput `11.66–11.69M sub/s`). `b13-r1` started under higher background load (`loadavg 2.96`) and ran ~2.5% slower (`119.76s`, sustained `11.41M sub/s`, canary shifted by one 42 ns clock tick `375 → 417 ns`, and one `8.41 ms` OS preemption occurred on `Exchange F=64, L=64`). Retaining `b13-r1` honestly in all cross-run `[min, max]` ranges ensures every reported effect that exceeds run spread is robust to real host variance.
- **Validation & D080:** `278 / 278` pre-timing oracle checks passed; `173,565 / 173,565` post-batch structural work digests passed; `5 / 5` allocation self-controls passed (`zero_work`, `positive_ordinary`, `positive_array`, `positive_aligned`, `positive_sized_delete`); **`43 / 43` D080 ladder read and match cells passed** (`0` allocations/op across both `single_op` and `d080_steady_trace`).
- **Resolution gating:** `114 / 278` cells failed the `5 × 41 ns = 205 ns` clock resolution gate (or `> 1%` zero-tick fraction) and automatically suppressed individual per-op percentiles in favor of companion `batched_mean` (`500` batches/run). All resolved `q2_sweep_grid` cells (`n = 100,000`) support `p50`, `p95`, `p99`, and `p99.9`; all other resolved `single_op` cells (`n = 10,000`) support `p50`, `p95`, and `p99` (with `p99.9` explicitly suppressed).
- **Fidelity verification:** Independent regeneration (`build/b1-3` vs `build/b1-3-regen`) is **byte-for-byte identical**, `verify_fidelity.py` passed (`0` errors across all `46.86M` CSV rows, `173,565` batch records, CCDFs, time-order samples, paired deltas, D080 dual-mode counters, `node --check`, and offline URL audit), and visual QA via `html_preview` confirmed clean rendering at `1280px` desktop, `390px` mobile, and `1240px` SVG (`consoleMessages: []`).

---

## 3. Engineering Analysis

> **Methodology rule:** Throughout this analysis, **measured observations** (direct metrics, paired same-boundary deltas, and `gojupa_b1_alloc` counters) are kept strictly separate from **causal hypotheses** (inferred from `src/` structure and awaiting targeted hardware-counter or prototype experiments). Percentiles are never subtracted across boundaries (`Ladder`, `Book`, `Exchange`), nor pooled across runs.

### 3.1 Where Submission Time Is Spent

#### Sustained Balanced-Cycle Throughput (Separate from Single-Op Latency)
Across 5 runs × 5 batches (`~1.5 s` each; `66` submissions, `64` executions, `128` fills, `64` trades, `72` depth updates, plus `sink.clear()` once per cycle from an empty book):
- **Submissions/sec:** median **`11,674,470 sub/s`** (`[11,405,758, 11,687,241]`)
- **Executions/sec:** median **`11,320,698 exec/s`** (`[11,060,130, 11,333,082]`)
- **Time/cycle:** median **`5,653 ns/cycle`** (`[5,647, 5,787]`, `~85.7 ns` amortized per submission)

#### Single-Operation Regime (`batched_mean`, `P = 64, N = 512`, `buy` side)
| Operation | Boundary | Median `ns/op` `[min, max]` | Allocs / op | Req Bytes / op | Frees / op |
| --- | --- | ---: | ---: | ---: | ---: |
| `lowest_price_occupied` (`both`) | `ladder` | `2.87 [2.87, 2.89]` | `0` | `0` | `0` |
| `highest_price_occupied` (`both`) | `ladder` | `7.35 [7.35, 7.70]` | `0` | `0` | `0` |
| `depth_at_hit` / `depth_at_miss` (`both`) | `ladder` | `7.59` / `7.31` | `0` | `0` | `0` |
| `reject_zero_quantity` / `unknown` / `zero_on_unknown` | `exchange` | `6.64` / `6.69` / `6.58` | `0` | `0` | `0` |
| `insert_existing_level` | `ladder` / `book` / `exchange` | `9.44` / `20.85` / `67.87` | `0` / `0` / `1` | `0` / `0` / `32` | `0` / `0` / `0` |
| `insert_new_level` | `ladder` / `book` / `exchange` | `61.76` / `135.94` / `126.27` | `3` / `3` / `4` | `4,184` / `4,184` / `4,216` | `0` / `0` / `0` |
| `match_partial` | `ladder` / `book` / `exchange` | `5.76` / `23.02` / `93.16` | `0` / `1`\* / `0` | `0` / `24`\* / `0` | `0` / `0` / `0` |
| `match_full_with_successor` | `ladder` / `book` / `exchange` | `4.55` / `22.23` / `102.90` | `0` / `1`\* / `0` | `0` / `24`\* / `0` | `0` / `0` / `1` |
| `match_last_order_removed` | `ladder` / `book` / `exchange` | `52.44` / `142.11` / `215.61` | `0` / `1`\* / `0` | `0` / `24`\* / `0` | `3` / `3` / `4` |

*\*Note on `OrderBook` allocation column:* `gojupa_b1_alloc` passes a fresh `MatchResult` to `q1_match_state`/`q2_sweep_grid` `book` cells (`1` alloc = `24 B` for `executions`), whereas `q3_buffers__book__warmed` and `q3_buffers__book__prior_h0/h64` prove **`0` allocs** when `MatchResult` is reused.

#### Multi-Fill Sweep Regime (`q2_sweep_grid`, `P = 128, N = 1,024`, `buy` exact, `n = 100,000`/run)
| `(F, L)` | `OrderBook` `p50` (`ns`) | `OrderBook` `p99` / `p99.9` (`ns`) | `Exchange` `p50` (`ns`) | `Exchange` `p99` / `p99.9` (`ns`) | `Exchange` Allocs / Frees |
| --- | ---: | ---: | ---: | ---: | ---: |
| `F=1, L=1` | `200.0` (batch mean) | suppressed (`RES`) | `246.4` (batch mean) | suppressed (`RES`) | `0` / `4` |
| `F=4, L=1` | `252.9` (batch mean) | suppressed (`RES`) | `250 [250, 250]` | `250` / `375` | `0` / `7` |
| `F=4, L=4` | `250 [250, 250]` | `292` / `375` | `417 [417, 458]` | `459` / `583` | `0` / `16` |
| `F=16, L=1` | `208 [208, 291]` | `209` / `333` | `708 [708, 792]` | `750` / `916` | `0` / `19` |
| `F=16, L=4` | `375 [333, 417]` | `375` / `500` | `917 [917, 958]` | `959` / `1,125` | `0` / `28` |
| `F=16, L=16` | `1,125 [1,125, 1,167]` | `1,209` / `1,458` | `1,750 [1,750, 1,791]` | `1,916` / `2,083` | `0` / `64` |
| `F=64, L=1` | `583 [542, 917]` | `584` / `709` | `2,625 [2,584, 2,959]` | `2,750` / `2,875` | `0` / `67` |
| `F=64, L=4` | `792 [792, 1,167]` | `875` / `1,042` | `2,875 [2,875, 3,208]` | `3,041` / `3,250` | `0` / `76` |
| `F=64, L=16` | `1,584 [1,583, 1,833]` | `1,667` / `1,875` | `3,750 [3,750, 3,959]` | `3,917` / `7,042` | `0` / `112` |
| `F=64, L=64` | `4,916 [4,875, 4,958]` | `5,333` / `9,917` | `7,250 [7,250, 7,334]` | `7,750` / `13,333` | `0` / `256` |

- **Observation 1 (Price-level churn dominates):** Holding `F = 64` fixed, moving from `L = 1` to `L = 64` adds **`+4,333 ns`** (`[+3,958, +4,416]`) on `OrderBook` (`buy`) and **`+4,666 ns`** (`[+4,291, +4,749]`) on `Exchange` (`buy`) — and **`+4,667 ns` / `+5,000 ns`** on `sell` — averaging **`~69–79 ns` per additional exhausted price level**. By contrast, holding `L = 4` fixed and increasing `F` from `4` to `64` (`+60` fills) adds **`+542 ns`** (`buy`) / **`+875 ns`** (`sell`) at `OrderBook` (`~9–15 ns/fill`) and **`+2,458 ns`** (`buy`) / **`+2,750 ns`** (`sell`) at `Exchange` (`~41–46 ns/fill`).
- **Observation 2 (`Exchange` per-fill work is substantial on concentrated fills):** At `F = 64, L = 1`, `OrderBook` `p50` is `583 ns` while `Exchange` `p50` is `2,625 ns`; yet expanding `L` from `1` to `64` adds almost the same increment at both boundaries (`+4.33 µs` vs `+4.67 µs`).
- **Observation 3 (Consistent `buy` vs `sell` asymmetry):** Across every `F = 64` sweep and `N = 4,096` snapshot, `sell` is measurably slower than `buy`: `Book F=64, L=1` is `958 ns` (`sell`) vs `583 ns` (`buy`, **`+375 ns`**); `Book F=64, L=64` is `5,625 ns` vs `4,916 ns` (**`+709 ns`**); `Exchange F=64, L=64` is `8,000 ns` vs `7,250 ns` (**`+750 ns`**); `snapshot_create N=4096` is `21,834–21,875 ns` (`sell`) vs `15,834–15,875 ns` (`buy`, **`+6,000 ns`**).
- **Causal hypotheses (grounded in `src/`, to be verified by profiling/prototype):**
  1. In `src/price_ladder.hpp` + `src/price_level.hpp`, each `PriceLevel` owns a `std::deque<Order>` inside a `std::map<Price, PriceLevel>` node. Inserting a new level allocates `1` map node + `1` deque pointer array + `1` `4,096 B` deque block (`3` allocs, `4,184 B`), and erasing an exhausted level frees all three (`3` frees/level: `198` frees at `Book F=64, L=64`).
  2. In `src/exchange.hpp`, each fill performs three execution-list passes (`order_owners_.contains()`, `order_owners_.find()` + `order_owners_.erase()`, and depth-key scanning) plus `3` synchronous event publications (`2` fills + `1` trade), explaining the `~41–46 ns/fill` `Exchange` scaling vs `~9–15 ns/fill` at `OrderBook`.
  3. In libc++ `std::map`, `begin()` reads a cached `__begin_node_` (`O(1)`), whereas `rbegin()` and `std::prev(end())` descend the right spine from the root (`O(log P)`). `OrderBook::matchOrder<Side::sell>` calls both `bids_.highestPrice()` (`rbegin()`) and `bids_.matchHighestOrder()` (`std::prev(end())`) on every fill iteration (`128` right-spine descents for `F = 64`), directly matching `q6_ladder_reads` where `lowest_price_occupied` is flat `2.87 ns` while `highest_price_occupied` grows `3.07 → 5.73 → 7.35 → 9.01 ns` across `P = 1..256`.

---

### 3.2 What Drives Tail Latency

With `n = 100,000` samples/run on sweeps (supporting `p99.9` with `≥ 100` upper-tail observations per run) and `n = 10,000` on other cells (supporting `p99`):

1. **Steady-state `p99` is tight (`1.04×–1.10×` `p50`):**
   - `Exchange F=64, L=1`: `p50 = 2,625 ns`, `p99 = 2,750 ns` (`1.05×`).
   - `Exchange F=64, L=16`: `p50 = 3,750 ns`, `p99 = 3,917 ns` (`1.04×`).
   - `Exchange F=64, L=64`: `p50 = 7,250 ns`, `p99 = 7,750 ns` (`1.07×`).
2. **Repeatable `p99.9` cliff appears specifically when `L` (and per-op deallocations) is large:**
   - `Book F=64, L=1`: `p99.9 = 709 ns` (`[708, 2,583]`, `1.22×` `p50` in 4/5 runs).
   - `Book F=64, L=64`: `p99.9 = 9,917 ns` (`[7,208, 10,125]`, **`2.02×` `p50`** across all 5 runs).
   - `Exchange F=64, L=16`: `p99.9 = 7,042 ns` (`[4,792, 17,958]`, **`1.88×` `p50`**).
   - `Exchange F=64, L=64`: `p99.9 = 13,333 ns` (`[12,166, 18,292]`, **`1.84×` `p50`** across all 5 runs).
   - **Causal hypothesis:** At `L = 64`, every operation executes `198` (`Book`) to `256` (`Exchange`) `free()` calls (`64` 4-KiB deque blocks + `64` deque maps + `64` RB-tree nodes + `64` hash nodes), periodically crossing macOS `libmalloc` magazine/depot coalescing thresholds every ~`10^3` operations.
3. **Cold buffer growth adds a deterministic latency step (`q3_buffers`, `F=64, L=16`):**
   - `Exchange growing`: `p50 = 4,666 ns`, `p99 = 4,834 ns` (`15` allocs, `17,328 B`) vs `Exchange warmed`: `p50 = 3,709 ns`, `p99 = 3,834 ns` (`0` allocs) — paired delta **`+916 ns`** (`buy`, `[+709, +958]`) and **`+833 ns`** (`sell`, `[+792, +1,041]`). At `OrderBook`: **`+251 ns`** (`7` allocs, `3,048 B`).
   - **Confounder disclosed:** `growing` rebuilds fresh `Exchange`/`MatchResult` instances per sample, touching colder cache lines than the single warmed instance; isolating pure reallocation spikes from cold-cache effects requires a targeted trace.
4. **Non-repeatable `raw_max` outliers are host-level OS preemptions:**
   - Across `100,000`-sample sweeps, `raw_max` typically lands in `17–95 µs` across all 5 runs, with one `8.41 ms` OS scheduler preemption in `b13-r1` (`Exchange F=64, L=64`). These are unpinned macOS OS/background-load artifacts, not repeatable engine defects.

---

### 3.3 Which Operations Allocate

Measured by the separate `gojupa_b1_alloc` binary (`5/5` self-controls passed, `d080_passed = true`, global C++ `operator new`/`new[]`/`delete`/`delete[]` coverage; direct `malloc`/`mmap`/page faults unobserved):

| Workload / Path | Allocs / op | Requested Bytes / op | Frees / op | Notes |
| --- | ---: | ---: | ---: | --- |
| **D080 Ladder reads (`19/19`)** | **`0`** | **`0`** | **`0`** | Verified in `single_op` & `d080_steady_trace` |
| **D080 Ladder matches (`24/24`)** | **`0`** | **`0`** | `0` (partial/succ), `3` (last removed) | Verified in `single_op` & `d080_steady_trace` |
| `ctrl_rejections` (all 3) & `recorder_clear` | **`0`** | **`0`** | **`0`** | Warmed `RecordingEventSink` |
| `Exchange` exact sweeps & `warmed` (`F=1..64`) | **`0`** | **`0`** | `F + 3L` (e.g., `256` at `F=64, L=64`) | Zero new allocs; heavy deallocation |
| `Ladder`/`Book` `insert_existing_level` | **`0`** | **`0`** | **`0`** | Steady-state warm deque |
| `Exchange` `insert_existing_level` | **`1`** | **`32`** | `0` | `order_owners_` `unordered_map` node |
| `Ladder`/`Book` `insert_new_level` | **`3`** | **`4,184`** | `0` | `std::map` node + `std::deque` map + `4,096 B` block |
| `Exchange` `insert_new_level` & `residual` (`R=1`) | **`4`** | **`4,216`** | `0` (insert) / `F + 3L` (residual) | `3` ladder (`4,184 B`) + `1` route (`32 B`) |
| `OrderBook` cold `growing` (`F=64, L=16`) | **`7`** | **`3,048`** | `54` (`48` ladder + `6` vec growths) | `MatchResult::executions` doubling `1→64` |
| `Exchange` cold `growing` (`F=64, L=16`) | **`15`** | **`17,328`** | `125` | `MatchResult` + `private_events_` + `public_events_` |
| `Book`/`Exchange` `snapshot_create` (`N=64 / 512 / 4096`) | **`7 / 10 / 13`** | **`3,048 / 24,552 / 196,584`** | **`6 / 9 / 12`** | Unreserved `std::vector<Order>` growth (`~48 B/order`) |
| `Book`/`Exchange` `snapshot_destroy` | **`0`** | **`0`** | **`1`** | Single buffer free (`32–744 ns`) |

---

### 3.4 How Performance Scales with Workload Complexity

1. **Occupied prices `P ∈ {1, 16, 64, 256}` (fixed `N = 512`):**
   - `lowestPrice()`: `O(1)` (`2.87 → 2.87 → 2.87 → 2.87 ns`).
   - `highestPrice()`: **`O(log P)`** (`3.07 → 5.73 → 7.35 → 9.01 ns`) — empirical deviation from `O(1)` due to libc++ `std::map::rbegin()` right-spine traversal.
   - `depthAt()` hit / miss: `O(log P)` (`2.88 → 6.31 → 7.59 → 10.48 ns`, `~1.0 ns` per RB-tree level).
   - `insert_new_level` & `match_last_order_removed`: grow modestly at `Ladder` (`58.8 → 72.0 ns` insert; `51.2 → 52.3 ns` match for `P=16..256`), but jump sharply at `P = 256` in `Book`/`Exchange` companion batches (`Exchange insert_new`: `93 → 106 → 126 → 433 ns`). **Confounder:** at `P = 256`, each `PriceLevel` holds a 4 KiB deque block (`~1 MiB` per book × `16` companion exchanges = `~16 MiB` working set, exceeding L2 cache).
2. **Sweep fills `F` vs distinct levels `L` (`P = 128, N = 1,024`):**
   - Empirically additive linear model on resolved `buy` exact sweeps:
     - `OrderBook`: `~9–15 ns × F + ~69–74 ns × L`
     - `Exchange`: `~41–46 ns × F + ~74–79 ns × L`
   - Adding a `1`-unit `residual` (`R = 1`) adds a fixed **`+42 to +84 ns`** (1–2 clock ticks across all resolved `(F, L)` cells) plus `4` allocs (`4,216 B`).
3. **Prior result length `H ∈ {0, 64}` at equal capacity (`cap = 64`):** Flat within noise (`buy`: `-1.08 ns [-5.22, +1.62]`, `sell`: `+1.29 ns [-4.06, +1.94]`, inconsistent direction).
4. **Active remote routes `remote ∈ {0, 1024, 65536}` (`q4_routing`):** Flat across 65,536 remote orders (`routing_partial_hit` `41.75 → 41.63 → 41.69 ns` buy, `45.86 → 45.85 → 46.00 ns` sell; `routing_sweep_residual` `p50` `958 → 958 → 958 ns` buy, `1,042 → 1,083 → 1,042 ns` sell).
5. **Observation payload `N ∈ {64, 512, 4096}` (`q5_observation`):** Linear in `N` (`750 → 2,333 → 15,834 ns` buy, `~3.8 ns/order`; `21,834 ns` sell, `~5.3 ns/order`). `recorder_clear` is constant **`0.86–1.22 ns`** across `F=1..sustained_cycle`.

---

### 3.5 Optimization Priority Ranking

#### Investigate First: Price Ladder & Per-Level FIFO Storage (`MapPriceLadder` + `PriceLevel`)
- **Evidence:** Largest, most consistent, multi-dimensional bottleneck in B1.3:
  1. **`4,184 B` (`3` allocs) per new price level** (`+52–57 ns` at `Ladder`, `+214–297 ns` at `Exchange P=256`) and **`3` frees per exhausted level** (`+47–54 ns` at `Ladder`, `+139–181 ns` at `Book`/`Exchange P=256`).
  2. **Dominant sweep driver:** `+4,333 to +5,000 ns` for `L=64 − L=1` (`~69–79 ns/level`) across both `OrderBook` and `Exchange`, driving the **`~2×` `p99.9` tail cliff** (`9.9–13.3 µs`) on high-`L` sweeps.
  3. **Cache amplification:** `4 KiB` per `std::deque` inflates a 256-level book to `~1 MiB` for just `512` orders (`12 KiB` of actual `Order` structs — an **~85× memory overhead**!).
  4. **Eliminates `buy`/`sell` asymmetry:** Caching/indexing both best-bid and best-ask ends removes `O(log P)` right-spine walks in `highestPrice()`/`matchHighestOrder()` (`+375–750 ns` on `sell` `F=64` sweeps).
- **Falsifiable next experiment:** Implement one alternative `PriceLadderLike` container (e.g., sorted flat array or B-tree of price levels with compact pooled/intrusive FIFO queues instead of per-level `std::deque`), verify D080 (`0` allocs on all `43/43` ladder read/match cells), and re-run the identical B1.3 `q1_insert`, `q1_match_state`, `q2_sweep_grid`, and `q6_ladder_reads` traces on the same reference host.

#### Secondary Follow-Up (After Price Storage): `Exchange` Multi-Pass Fill Processing & Buffer Pre-Warming
- **Evidence:** At `F = 64, L = 1`, `Exchange` adds `~41–46 ns/fill` vs `~9–15 ns/fill` at `OrderBook`, and unprimed `Exchange` buffer growth adds `+833–916 ns` (`15` allocs, `17.3 KiB`).
- **Confounder & next step:** Separate the `Exchange` per-fill gap into (a) duplicate `order_owners_.contains()` + `find()` + `erase()` passes vs (b) synchronous `RecordingEventSink` event copies using a targeted hardware-counter profile before altering `Exchange::validateMatchResult`'s validation boundary. Startup pre-reserving of `match_result_` and recorder vectors is a low-risk cold-start fix once steady-state storage is settled.

---

### 3.6 Optimizations the Evidence Does NOT Justify

| Candidate Optimization | B1.3 Evidence | Why Not Justified Now |
| --- | --- | --- |
| **Replace `Exchange::order_owners_` (`unordered_map`) for large `A`** | `remote=65536 − 0`: `-0.12` to `+0.22 ns` (`partial_hit`), `0.0 ns` `p50` (`sweep_residual`) | Zero measurable scaling penalty up to 65,536 active routes; table-size sensitivity is unproven. (Separate from the duplicate `contains`+`find` question above.) |
| **Optimize `MatchResult::executions.clear()` for prior history `H`** | `prior_h64 − prior_h0`: `-1.08` to `+1.29 ns` (inconsistent direction) | `Execution` is trivially destructible; `clear()` is already `O(1)` in practice. |
| **Optimize `RecordingEventSink::clear()`** | `0.86–1.22 ns` across `4` to `264` events, `0` allocs/frees | Already negligible (`~1 ns`). |
| **Optimize rejection fast paths (`ctrl_rejections`)** | `6.58–6.69 ns`, `0` allocs/frees | Already sub-7 ns with zero allocation. |
| **Micro-optimize `lowestPrice` / `match_partial` / `match_full_with_successor`** | `2.87 ns` / `5.5–5.8 ns` / `4.4–5.0 ns`, `0` allocs/frees | Already near memory/call floor; optimize level create/erase and `highestPrice` instead. |
| **Optimize `snapshot()` for submission latency** | `15.8–21.9 µs` (`N=4096`), outside submission timer | Keep diagnostics outside hot-path timing; trivial `reserve()` only matters if snapshots become a frequent diagnostic bottleneck. |

---

## 4. Honest Uncertainty, Limitations & Remaining Risks

1. **Coarse `41 ns` macOS clock:** `114 / 278` short single-op cells are below the `205 ns` (`5×`) resolution gate and rely on companion `batched_mean` (individual per-op tails unavailable for those 114 cells on macOS; a `1 ns` Linux `CLOCK_MONOTONIC` host would resolve most of them).
2. **Host power & background load:** All 5 runs ran on `Battery Power` with non-zero desktop load (`loadavg 2.96 → 1.38`) and no CPU pinning; `b13-r1` exhibited `+11.20%` canary drift (one 42 ns tick) and one `8.41 ms` OS preemption. Cross-run spreads are reported explicitly and never hidden.
3. **Companion-batch cache confounder:** Companion `batched_mean` for `Book`/`Exchange` `single_op` cells and `q3_buffers` `growing` allocate multiple instances (`16` or `64`), amplifying cache-footprint effects (most visible at `P = 256` due to `4 KiB` per `std::deque` level).
4. **Unobserved memory & private capacities:** `gojupa_b1_alloc` observes C++ global `operator new`/`new[]`/`delete`/`delete[]` only (not direct `malloc`/`mmap`/OS page faults); private `Exchange` and `RecordingEventSink` capacities and hash bucket counts remain `"unknown"`.
5. **Synthetic balanced throughput:** `11.67M sub/s` characterizes a deterministic empty-to-empty cycle with synchronous in-memory recording; it makes no claim about open-loop arrival latency, network/FIX framing, or real venue order flow.
6. **Production code untouched:** Zero changes to `src/` or `tests/`; no optimization was applied in this PR.
