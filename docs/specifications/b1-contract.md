# B1.1 Frozen Benchmark Contract

**Status:** Frozen prior to B1.2 harness implementation (2026-12-22).
**Parent specification:** [B1 · What makes an order expensive?](benchmark-baseline.md)
**Production baseline commit:** `4877175af5ba3b053b3c92987b62d76e62effa6f` (tree verified identical on `src/` and `tests/`).
**Frozen acceptance test commit:** `5d4256786222e2c62def3df747475bbd3fce9ee9` (`tests/acceptance/` and `tests/support/slice_one_fixture.hpp`).
**Schema version:** `gojupa.b1.v1`
**Generator version:** `b1_gen_v1`
**Default seed:** `42`

> This contract freezes workload definitions, metric boundaries, expected counts, resolution and statistical gating rules, allocation instrumentation requirements, artifact schemas, and independent validation fixtures before writing B1.2 harness code. Pilot runs validate the harness and visualization pipeline; **a pilot alone is never the B1.3 baseline.**

---

## 1. Cell Identity & Canonical Generator

Every cell has a stable, unique `cell_id` of the form:

```
<group>__<boundary>__<variant>__<side>__<params>
```

- `<group>`: one of the 9 workload groups below.
- `<boundary>`: `ladder`, `book`, `exchange`, `observation`, or `sustained`.
- `<variant>`: specific workload variant name.
- `<side>`: `buy`, `sell`, or `both` (for symmetric/empty/cycle cells).
- `<params>`: sorted `key=value` tokens separated by `_` (e.g., `P=64_N=512`, `F=16_L=4`).

### Price, Quantity, Side & Digest Conventions

- All prices are deterministic integer ticks using `Price::fromWhole(tick)` (raw value `tick * 1'000'000`). No binary floating-point values enter price construction or matching.
- Center reference price: `base_price = 1000` (so resting asks occupy ascending ticks starting at `1000`, resting bids occupy descending ticks starting at `999` or symmetric mirror around `1000` so prices stay positive and far from overflow).
  - Specifically, for resting opposite-side ladders of `P` occupied prices:
    - Incoming `buy` (resting `asks`): occupied ask prices are `1000 + i` for `i ∈ [0, P)`. Best ask is `1000`. Non-crossing same-side resting bid prices: existing = `999`, new = `998` (when incoming is `buy` resting on `bids` with bids seeded at `999, 998, ...`, existing = `999`, new = `1000`? Wait — keep non-crossing unambiguous!).
    - To keep `q1_insert` strictly non-crossing with the opposite side empty:
      - `side=buy`: bids seeded at descending prices `999, 998, ..., 999 - (P - 1)`. Best bid is `999`. `insert_existing_level` inserts a `buy` at `999`. `insert_new_level` inserts a `buy` at `1000` (one tick better than best bid, opposite asks empty -> pure rest).
      - `side=sell`: asks seeded at ascending prices `1000, 1001, ..., 1000 + (P - 1)`. Best ask is `1000`. `insert_existing_level` inserts a `sell` at `1000`. `insert_new_level` inserts a `sell` at `999` (one tick better than best ask, opposite bids empty -> pure rest).
    - For `q1_match_state` (incoming side empty, opposite side seeded with `P` levels):
      - `side=buy`: asks seeded at `1000, 1001, ..., 1000 + (P - 1)`. Best ask is `1000`. Incoming `buy` at `1000`.
      - `side=sell`: bids seeded at `999, 998, ..., 999 - (P - 1)`. Best bid is `999`. Incoming `sell` at `999`.
    - For `q6_ladder_reads` (single ladder, `side=both` since `MapPriceLadder` is side-agnostic and both `lowestPrice` and `highestPrice` are tested; keys `{1000..1000+P-1}`):
      - `depth_at_hit`: queries median occupied price `1000 + (P / 2)`.
      - `depth_at_miss`: occupied prices are spaced by 2 ticks (`1000 + 2*i` for `i ∈ [0, P)`), and `depth_at_miss` queries the unoccupied interior midpoint `1000 + 2*(P / 2) - 1` (for `P=1`, queries `1001`, which is unoccupied and outside the single key `1000` — explicitly noted as an adjacent miss since no interior exists for `P=1`).
    - For `q2_sweep_grid` (opposite side seeded with `P = 128` levels, `N = 1,024` orders, incoming side empty):
      - `side=buy`: asks at `1000 + i` for `i ∈ [0, 128)`. Incoming `buy` crosses at `1000 + (L - 1)`.
      - `side=sell`: bids at `999 - i` for `i ∈ [0, 128)`. Incoming `sell` crosses at `999 - (L - 1)`.
      - `exact`: incoming qty = `F`. `residual`: incoming qty = `F + 1` (leaves 1 unit resting at the incoming limit price).
- All quantities are deterministic positive integers (`uint32_t`).
- Arrival order at every price level is FIFO (`order_0`, `order_1`, ... in increasing `OrderId` order).
- Participants rotate deterministically across `ParticipantId{1..8}` for makers and `ParticipantId{101..108}` for takers (seeded with `seed = 42` for deterministic generator tagging, though all 9 workloads are structurally deterministic for a given `seed`).
- **Canonical 64-bit FNV-1a fixture digest (`fixture_digest`):**
  - FNV-1a offset basis `14695981039346656037ULL`, prime `1099511628211ULL`.
  - Streams little-endian fixed-width representations of: `generator_version` bytes, `seed` (`u64`), `cell_id` bytes, initial resting orders in canonical order `(instrument_id:u32, side:u8, price_raw:i64, quantity:u32, participant_id:u32)`, followed by the measured command(s).
  - Post-operation **work digest (`work_digest`)** hashes: `accepted:u8`, `order_id_or_reject:u64`, `exec_count:u64`, `incoming_remaining:u32`, each execution `(price_raw:i64, resting_id:u64, exec_qty:u32, resting_rem:u32)`, `private_events_count:u64`, `public_events_count:u64`, `trade_count:u64`, `depth_update_count:u64`, `fill_count:u64`, `reject_count:u64`, and final depth at affected keys.
  - **Structural work digest (`structural_work_digest`)** hashes the same execution, count, and affected-depth fields without volatile monotonic `OrderId`s so every timed batch verifies genuine observed results (never copying expected digests into observed fields).
  - **Snapshot digest (`snapshot_digest`)** hashes canonical descending bids then ascending asks `(id:u64, price_raw:i64, qty:u32, side:u8)`.

---

## 2. Exact Catalog of All 9 Workload Groups (278 Cells)

### Group 1 · `q1_insert` (48 cells)
- **Question:** Q1 — Should we investigate price storage? (Insert into existing vs new level across `P` with constant `N = 512`).
- **Variants:** `insert_existing_level`, `insert_new_level`.
- **Boundaries:** `ladder`, `book`, `exchange`.
- **Sides:** `buy`, `sell`.
- **Scale:** `P ∈ {1, 16, 64, 256}`, constant total orders `N = 512` (`orders_per_level = 512 / P ∈ {512, 32, 8, 2}`).
- **Timed call:** `ladder.addRestingOrder(order)` / `book.newOrder(order, result)` / `exchange.newOrder(taker, req)`.
- **Reset discipline:** `insert_new_level` matches off the single better-price resting order outside the timer. `insert_existing_level` matches off one front unit order at the best price outside the timer (keeping `P`, `N=512`, and `512/P` orders/level warm-cached and eliminating cold-rebuild asymmetry against `insert_new_level`; steady-state FIFO turnover is disclosed).
- **Expected counts per op:** `F=0, R=1, D=1` (0 fills, 0 trades, 1 depth update, 0 private events, 1 public event at Exchange).
- **Count:** `2 × 3 × 2 × 4 = 48`.

### Group 2 · `q1_match_state` (72 cells)
- **Question:** Q1 & Q6 — Completion states (partial fill, full fill with successor, last order removed) + D080 coverage on ladder matches.
- **Variants:**
  - `match_partial`: best level front order has quantity `kPartialFillFrontQty = 200,000` (matching `routing_partial_hit`), incoming qty = `1` (every hit stays a true partial fill against the same front order without cold-rebuilding the book, keeping `P` and `N=512` warm-cached across all samples).
  - `match_full_with_successor`: best level has ≥2 unit orders (true for all `P ∈ {1, 16, 64, 256}` since `512/P ≥ 2`); incoming qty = `1` pops front, successor remains.
  - `match_last_order_removed`: best level has exactly `1` unit order; incoming qty = `1` pops it and erases the level. Remaining `P - 1` levels hold `511` unit orders distributed as evenly as possible (`q = 511/(P-1)`, `r = 511%(P-1)` across worse levels) so `N = 512` for `P ∈ {16, 64, 256}`. **At `P = 1`, `N = 1` is mathematically forced** (cannot have 512 orders on 1 level while having only 1 order at the best level); recorded explicitly in `params` as `P=1_N=1` and flagged in metadata.
- **Boundaries:** `ladder`, `book`, `exchange`.
- **Sides:** `buy`, `sell`.
- **Expected counts per op:** `F=1, R=0, D=1` (`2` private fills, `1` trade, `1` depth update; `2` private, `2` public events at Exchange).
- **D080 requirement:** All `24` `ladder` cells MUST record `alloc_calls == 0` (frees permitted and recorded separately).
- **Count:** `3 × 3 × 2 × 4 = 72`.

### Group 3 · `q6_ladder_reads` (19 cells)
- **Question:** Q6 — Does D080 hold on ladder reads (including empty and misses)?
- **Empty (`P=0, N=0, side=both`):** `lowest_price_empty`, `highest_price_empty`, `depth_at_empty_miss` (3 cells).
- **Occupied (`P ∈ {1, 16, 64, 256}, N=512, side=both`):** `lowest_price_occupied`, `highest_price_occupied`, `depth_at_hit`, `depth_at_miss` (16 cells).
- **Boundary:** `ladder`.
- **D080 requirement:** All `19` cells MUST record `alloc_calls == 0` and `free_calls == 0`.
- **Count:** `3 + 16 = 19`.

### Group 4 · `q2_sweep_grid` (80 cells)
- **Question:** Q2 & Q3a — Is the number of fills `F` or distinct prices `L` more important? Exact fill vs residual at fixed `F`.
- **Grid:** `F ∈ {1, 4, 16, 64}`, `L ∈ {1, 4, 16, 64}` with `L ≤ F` → `10` valid `(F, L)` pairs: `(1,1), (4,1), (4,4), (16,1), (16,4), (16,16), (64,1), (64,4), (64,16), (64,64)`. Six pairs with `L > F` are mathematically impossible and rendered hatched.
- **Initial state:** Opposite side has exact `P = 128`, `N = 1,024`; incoming side is empty (`P = 0, N = 0`).
  - Best `L` prices hold `F` unit orders spread equally: `F / L` unit orders per level.
  - Remaining `128 - L` untouched worse prices hold `1,024 - F` unit orders distributed as evenly as possible (`base = (1024 - F) / (128 - L)`, `rem = (1024 - F) % (128 - L)` given to the first `rem` worse levels).
- **Variants:**
  - `exact`: incoming qty = `F`. Expected: `F` executions, `R = 0`, `D = L`, `same_side_depth_key = 0`, private = `2F`, public = `F + L` (`F` trades + `L` depth updates), total events = `3F + L`.
  - `residual`: incoming qty = `F + 1`. Expected: `F` executions, `R = 1`, `D = L + 1`, `same_side_depth_key = 1`, private = `2F`, public = `F + L + 1` (`F` trades + `L + 1` depth updates), total events = `3F + L + 1`.
- **Boundaries:** `book`, `exchange`.
- **Sides:** `buy`, `sell`.
- **Count:** `10 × 2 × 2 × 2 = 80`.

### Group 5 · `q3_buffers` (12 cells)
- **Question:** Q3b & Q3c — Should we study reusable buffers? (Prior result length `H` at equal capacity; warmed vs growing storage).
- **Subgroup 5a — Prior result length (`book`, 4 cells):**
  - `prior_h0` vs `prior_h64`: both call `result.executions.reserve(64)` so `capacity_before == 64` (verified before and after call).
  - `prior_h0`: `result.executions` starts empty (`size == 0`).
  - `prior_h64`: `result.executions` holds `64` prior synthetic `Execution` records (`size == 64`) before entering `book.newOrder`.
  - Measured workload: `F = 1, L = 1` exact fill on default `P = 64, N = 512` (8 unit orders per level), mirrored `buy`/`sell`.
  - Observable capacities: `result.executions.capacity()` = `64` before and after.
- **Subgroup 5b — Warmed vs growing storage (`book` & `exchange`, 8 cells):**
  - Variants: `growing` vs `warmed`.
  - Measured workload: `F = 64, L = 16` exact fill on `P = 128, N = 1,024`, mirrored `buy`/`sell`.
  - At `book`: `growing` constructs a brand-new `MatchResult` (capacity `0`) per sample outside the timer; `warmed` reuses a `MatchResult` already reserved/grown to `≥ 64` executions (capacity recorded explicitly before and after).
  - At `exchange`: `growing` constructs a brand-new unprimed `Exchange` + `RecordingEventSink` per sample (seeding only via pure-rest orders so internal `match_result_` and `private_events_` start unallocated); `warmed` runs the standard priming cycle + `sink.clear()` before seeding so internal buffers are already grown. Private `Exchange` / `RecordingEventSink` capacities and hash bucket counts are **strictly reported as `"unknown"`** (never inferred).
- **Count:** `4 + 8 = 12`.

### Group 6 · `q4_routing` (12 cells)
- **Question:** Q4 — Is owner routing worth profiling?
- **Setup:** Register `InstrumentId{1}` (local) and `InstrumentId{2}` (remote). Apply standard Exchange steady-state priming on `InstrumentId{1}`. **Seed local book `InstrumentId{1}` FIRST** (`P = 64, N = 512`, 8 unit orders per level). **THEN seed `remote ∈ {0, 1024, 65536}` unit resting orders on `InstrumentId{2}`** across `256` non-crossing levels (so local book state and local resting `OrderId`s are identical across all `remote` values). Record exact `local_seed_id_range`, `remote_seed_id_range`, and `first_incoming_id`.
- **Variants:**
  - `routing_partial_hit`: best local level front order has qty `2` (all others qty `1`), incoming qty = `1` (`F=1, L=1, R=0`). Matched `OrderId` is 100% identical across all `remote` values and across all samples (in-place reset restores front qty by rebuilding? No — `OrderBook` has no mutable handle; for `routing_partial_hit` each sample resets cleanly inside a fresh/reused exchange OR restores the exact partial order? WAIT: to preserve **exact identical matched `OrderId` across ALL samples** without mutating `src/`, we can maintain a bounded batch of pre-built exchanges for `remote ∈ {0, 1024}` and for `remote = 65536` use a single-op reset by consuming one order and restoring a fresh batch — wait: in `routing_partial_hit` a **partial** fill leaves the same `OrderId` in place with qty `1`, so re-seeding isn't needed only if qty was larger! Even better: seed the front resting order with qty `samples_per_batch + 1`? No — qty changes remaining count? No, `remaining_quantity` stays positive for every partial fill, matching the exact same `OrderId`, same `resting_owner`, same `order_owners_.contains/find`, zero `erase`, zero `emplace`! Wait: check `oracle` & `work_digest` — if front qty starts at `K + 1`, sample `i` sees `resting_remaining = K - i`, so the **workload state differs trivially in remaining qty** unless we either rebuild or document that exact detail. In B1.1, let's freeze:
    - For `routing_partial_hit`: front local resting order starts with qty = `N_batch + 1` (so every hit in the batch is a true partial fill against the exact same `OrderId` with zero routing table insert/erase; peak memory stays bounded to ONE `Exchange` even for `remote = 65536`! Each op does 1 `contains`, 1 `find`, 0 `erase`, 0 `emplace`, 1 `depthAt`). All `remote ∈ {0, 1024, 65536}` start with the exact same `local_seed_id_range`, exact same matched `OrderId`, and exact same remaining-quantity trajectory across the batch.
    - For `routing_sweep_residual`: `F = 16, L = 4, R = 1` on `P = 64, N = 512` (16 `contains`, 16 `find`, 16 `erase`, 1 `emplace`, exact ID history advances deterministically after each reset within the batch and is explicitly recorded in `id_history`; no local re-seed of remote orders needed between samples when we re-seed the 16 consumed local orders and cancel/consume the 1 residual? Wait: `src/` has no cancel, so we must match the residual with an untimed opposing fill of 1 unit and re-seed 16 local unit orders! That keeps the 65,536 remote orders alive in the single `Exchange` with bounded memory — AND explicitly advances `OrderId` history, which the spec explicitly says: *"Record changed ID history."*).
  - **Confounder explicitly disclosed:** Adding 65,536 remote orders increases resident memory and CPU cache footprint (L1/L2/L3 pressure) in addition to hash table load; a separate hardware profile is required before attributing slowdown solely to hashing.
- **Boundary:** `exchange`. **Sides:** `buy`, `sell`.
- **Count:** `2 × 3 × 2 = 12`.

### Group 7 · `q5_observation` (28 cells)
- **Question:** Q5 — Can diagnostics distort a run? Measure snapshot creation, destruction, and recorder clear separately.
- **Snapshot cells (24 cells):**
  - Variants: `book_snapshot_create`, `book_snapshot_destroy`, `exchange_snapshot_create`, `exchange_snapshot_destroy`.
  - Fixed `P = 64` occupied resting prices, `orders_per_price ∈ {1, 8, 64}` → `N ∈ {64, 512, 4096}`.
  - Sides: `buy`, `sell`.
  - Creation timer wraps `book.snapshot()` / `exchange.snapshot(id)` only; destruction happens outside creation timer (or inside destruction timer only, after untimed creation!).
  - Bytes per observation recorded: `N * sizeof(Order)` (payload) plus separate allocation-run requested bytes.
- **Recorder clear cells (4 cells):**
  - Variant: `recorder_clear`.
  - Payloads generated by executing real orders (outside timer) before each clear:
    - `F=1_L=1`: `V = 2, U = 2`.
    - `F=16_L=16`: `V = 32, U = 32`.
    - `F=64_L=16`: `V = 128, U = 80`.
    - `sustained_cycle`: `V = 128, U = 136` (from 1 full balanced cycle).
  - Timer wraps `sink.clear()` alone (`batch_size > 1` batched mean when sub-resolution).
- **Count:** `24 + 4 = 28`.

### Group 8 · `ctrl_rejections` (6 cells)
- **Question:** Distinct rejection controls kept separate from successful orders.
- **Variants:**
  - `reject_zero_quantity`: known `InstrumentId{1}`, `qty = 0`. Expected: `RejectReason::zero_quantity`, `1` private rejection, `0` public events, `0` IDs consumed, snapshot unchanged.
  - `reject_unknown_instrument`: unknown `InstrumentId{999}`, `qty = 1`. Expected: `RejectReason::unknown_instrument`, `1` private rejection, `0` public events, `0` IDs consumed, snapshot unchanged.
  - `reject_zero_on_unknown`: unknown `InstrumentId{999}`, `qty = 0`. Expected: `RejectReason::zero_quantity` (precedence rule!), `1` private rejection, `0` public events, `0` IDs consumed, snapshot unchanged.
- **Boundary:** `exchange`. **Sides:** `buy`, `sell`. Base book `P = 64, N = 512`.
- **Note:** Sink is cleared between samples outside the timer so `private_events_` remains warm without unbounded growth.
- **Count:** `3 × 2 = 6`.

### Group 9 · `sustained_throughput` (1 cell)
- **Question:** Single-threaded balanced throughput from empty book, including `sink.clear()` once per cycle inside the timer.
- **Cycle definition:**
  1. First half (buy aggressor): rest 8 unit sells at each of 4 ascending prices `1000, 1001, 1002, 1003` (`32` submissions, `32` depth updates), then submit 1 `buy` of qty `32` at `1003` (`1` submission, `32` executions, `64` fills, `32` trades, `4` depth updates). Book and `order_owners_` end empty.
  2. Second half (sell aggressor mirror): rest 8 unit buys at each of 4 descending prices `999, 998, 997, 996` (`32` submissions, `32` depth updates), then submit 1 `sell` of qty `32` at `996` (`1` submission, `32` executions, `64` fills, `32` trades, `4` depth updates). Book and `order_owners_` end empty.
  3. Call `sink.clear()` once at end of cycle inside the timed batch.
- **Exact counts per cycle:** `66` submissions, `64` executions, `128` fills, `64` trades, `72` depth updates (`128` private events, `136` public events).
- **Participant rotation:** Makers rotate deterministically across `ParticipantId{1..8}`; takers alternate across `ParticipantId{101..108}`.
- **Metrics reported:** `submissions_per_sec`, `executions_per_sec`, `ns_per_cycle`, `cycles_per_batch`, `batch_elapsed_ns`.
- **Count:** `1`.

**Total cells:** `48 + 72 + 19 + 80 + 12 + 12 + 28 + 6 + 1 = 278` cells.

---

## 3. Timing, Resolution & Priming Rules

1. **Clock:** `std::chrono::steady_clock` (monotonic). At the start of every timed process run, measure:
   - `clock_resolution_ns`: minimum nonzero positive delta across `10,000` consecutive `now()` transitions.
   - `empty_overhead_p50_ns`, `p95`, `min`, `max`: over `10,000` empty `[start, stop]` intervals with a compiler barrier inside.
2. **Steady-state Exchange priming:** Because pure-rest seeding never allocates `Exchange::match_result_->executions` or `RecordingEventSink::private_events_`, every steady-state `exchange` cell executes one fixed priming sequence on `InstrumentId{1}` (rest 64 unit sells across 16 ascending prices, buy 64 at the top to leave book and `order_owners_` empty, then `sink.clear()`) **before** seeding the benchmark state. Only `q3_buffers__exchange__growing__*` intentionally skips priming.
3. **Resolution gate (`single_op`):** Per-operation percentiles (`p50`, `p95`, `p99`, `p99.9`) are reported only if:
   - `median_run_p50_ns >= 5 * clock_resolution_ns`, AND
   - `max_run_zero_tick_fraction <= 0.01`.
4. **Batched-mean fallback (`batched_mean`):**
   - `q6_ladder_reads`, `q1_insert` (`ladder`), `q1_match_state` (`ladder`), `recorder_clear`, and `ctrl_rejections` are planned as `batched_mean` with fixed `batch_size = B` calibrated at startup (targeting batch elapsed `≥ 200 * clock_resolution_ns`, capped to keep peak batch memory bounded).
   - If any `single_op` cell fails the resolution gate on the host, the runner automatically executes a companion `batched_mean` series for that cell, and the reporter suppresses per-op percentiles for the failing `single_op` series in favor of the companion batch mean (`ns/op = batch_elapsed_ns / B`, individual tails suppressed).
5. **No cross-boundary percentile subtraction:** Never compute `Exchange p99 - Book p99` or `Book p50 - Ladder p50`. Only compute paired deltas `q_r(variant_B) - q_r(variant_A)` at the **same boundary within the same run `r`**.
6. **Batch memory & cache disclosure:** Whenever a cell builds a batch of fixtures for `batched_mean` or `growing`, record `estimated_peak_batch_bytes` and `batch_size` and disclose that multi-instance batches touch more cache lines than a single hot instance.
7. **Warm-up & Canary drift:** Every steady-state cell runs `warmup_calls` (≥ 1,000) before timing and records `warmup_first_half_median_ns` vs `warmup_second_half_median_ns`. Every timed run executes a fixed start-of-run and end-of-run canary (`q2_sweep_grid__book__exact__buy__F=16_L=4`, 500 samples) to measure empirical drift %.

---

## 4. Statistical & Uncertainty Contract

- **Nearest-rank percentile:** For sorted values $x_1 \le x_2 \le \dots \le x_n$ (1-indexed) and probability $p \in (0, 1)$, $\text{rank} = \lceil p \cdot n \rceil$ (clamped to $[1, n]$).
- **Upper-tail support gate:** Report percentile $p$ for a run ONLY if $n \cdot (1 - p) \ge 100$:
  - `p50`: requires $n \ge 200$
  - `p95`: requires $n \ge 2,000$
  - `p99`: requires $n \ge 10,000$
  - `p99.9`: requires $n \ge 100,000$
  - Unsupported percentiles are stored as `null` with `suppressed_reason` — never approximated or extrapolated.
- **Raw extrema:** Always retain all outliers; never trim or winsorize; always report `raw_min_ns` and `raw_max_ns` separately.
- **Across independent process runs (`r = 1..R`):**
  - Never average or pool per-run percentiles into a single pooled percentile.
  - Report per-run estimates individually, plus `median` and `[min, max]` range across runs.
- **Paired comparisons (same boundary, same run):**
  - $\Delta_r = q_r(B) - q_r(A)$ computed per run `r` using equal sample counts and randomized pair order inside each run.
  - Report all $\Delta_r$, median $\Delta$, `[min, max]` range, `direction_consistent` (`true` iff all nonzero $\Delta_r$ share the same sign and none flip sign), and `exceeds_run_spread` (`abs(median_delta) > max(spread_A, spread_B)` where `spread = max - min` across runs).

---

## 5. Allocation Instrumentation & D080 Contract

- Compiled into a separate Release binary (`gojupa_b1_alloc`) so timing binary `gojupa_b1_bench` carries zero hook overhead.
- Replaces all global C++23 allocation/deallocation overloads:
  - Ordinary `operator new(size_t)`, `operator delete(void*)`, sized `operator delete(void*, size_t)`, nothrow variants.
  - Array `operator new[](size_t)`, `operator delete[](void*)`, sized `operator delete[](void*, size_t)`, nothrow variants.
  - Aligned `operator new(size_t, std::align_val_t)`, `operator delete(void*, std::align_val_t)`, sized aligned `operator delete(void*, size_t, std::align_val_t)`, nothrow variants.
  - Aligned array `operator new[](size_t, std::align_val_t)`, `operator delete[](void*, std::align_val_t)`, sized aligned `operator delete[](void*, size_t, std::align_val_t)`, nothrow variants.
- Backed by `std::malloc`, `posix_memalign`, and `std::free`.
- Single-writer `AllocScope` tracks `alloc_calls`, `requested_bytes`, `free_calls` (non-null only), `null_deletes`, `array_alloc_calls`, `aligned_alloc_calls`, `sized_delete_calls`.
- **Mandatory pre-run self-controls** (any failure invalidates the run with non-zero exit):
  1. `zero_work`: `alloc_calls == 0`, `requested_bytes == 0`, `free_calls == 0`.
  2. `positive_ordinary`: single heap object allocated and freed (`alloc_calls >= 1`, `requested_bytes >= sizeof(T)`, `free_calls >= 1`).
  3. `positive_array`: `new T[N]` / `delete[]` (`array_alloc_calls >= 1`, `free_calls >= 1`).
  4. `positive_aligned`: `alignas(64)` over-aligned allocation (`aligned_alloc_calls >= 1`, `free_calls >= 1`).
  5. `positive_sized_delete`: direct `::operator new(32)` / `::operator delete(ptr, 32)` (`sized_delete_calls >= 1`), verifying sized-deallocation overloads directly even when the compiler disables `-fsized-deallocation` by default.
- **Coverage statement (persisted in `allocations.json`):** Covers C++ global `operator new`/`new[]`/`delete`/`delete[]` (ordinary, nothrow, sized, array, aligned). Does **not** observe direct `malloc`/`calloc`/`realloc`/`free`, `mmap`/`munmap`, OS page faults, or internal C-library allocations.
- **D080 invariant:** All `19` `q6_ladder_reads` cells and all `24` `q1_match_state` `ladder` cells MUST have `alloc_calls == 0` in both isolated single-op and multi-op steady traces (frees permitted on full fill / level exhaustion and reported separately).

---

## 6. Pilot vs Full B1.3 Campaign Budgets

| Parameter | B1.2 Pilot (executed here) | B1.3 Full Campaign (deferred) |
| --- | --- | --- |
| Status label | `pilot` (`PILOT ONLY — NOT B1.3 BASELINE`) | `full` |
| Independent timed runs | `3` | `≥ 5` |
| Separate alloc run | `1` | `1` |
| `single_op` samples/cell/run (sweeps) | `2,000` (supports `p50`, `p95`; suppresses `p99`, `p99.9`) | `100,000` (supports through `p99.9`) |
| `single_op` samples/cell/run (other) | `2,000` (supports `p50`, `p95`; suppresses `p99`, `p99.9`) | `10,000` (supports through `p99`) |
| `batched_mean` batches/cell/run | `200` | `≥ 500` |
| Warm-up calls (steady cells) | `1,000` | `≥ 1,000` |
| Sustained batches/run | `3 × 0.5 s` | `≥ 5 × 1.0 s` |
| Seed | `42` (run order RNG: `42 + run_idx`) | `42` (run order RNG: `42 + run_idx`) |
| Reference host | Current dev macOS ARM64 host (disclosed) | Dedicated quiet host (Linux preferred for 1 ns monotonic clock) |

Full status requires the complete Section 6 budget across all 278 validated workloads. Both manifest creation and report loading check recorded run metadata. Use `--run-kind pilot` for reduced tests and partial runs. Each sustained batch must actually reach one second. The runner estimates cycles from a probe, so allow headroom (for example `--sustained-seconds 1.5` consistently across runs). Check host conditions and independence separately before publishing.

---

## 7. Artifact Schema (`gojupa.b1.v1`)

All JSON files include `"schema_version": "gojupa.b1.v1"`.

- **`manifest.json`**: `artifact_id`, `schema_version`, `run_kind` (`"pilot"` | `"full"`), `completeness` (`"complete"` | `"partial"`), `generator_version`, `seed`, `production_baseline_commit`, `harness_commit`, `harness_dirty`, `production_tree_matches`, `src_sha256`, `frozen_tests_match`, `cell_count`, `expected_cell_count`, `timed_run_ids[]`, `failed_runs[]`, `alloc_run_file`, `validation_file`, `host_env`, `exclusions[]`, `config`.
- **`validation.json`**: `schema_version`, `passed`, `oracle_checks_passed`, `oracle_checks_total`, `cells[]` (`cell_id`, `fixture_digest`, `work_digest`, `expected_work_digest`, `structural_work_digest`, `expected_structural_work_digest`, `snapshot_digest`, `expected_counts`, `observed_counts`, `id_history`, `passed`, `error`).
- **`allocations.json`**: `schema_version`, `coverage_statement`, `controls[]` (`name`, `passed`, `alloc_calls`, `requested_bytes`, `free_calls`, `array_alloc_calls`, `aligned_alloc_calls`, `sized_delete_calls`, `null_deletes`), `d080_passed`, `d080_violations[]`, `cells[]` (`cell_id`, `mode`, `ops`, `alloc_calls_per_op`, `requested_bytes_per_op`, `free_calls_per_op`, `array_alloc_calls_per_op`, `aligned_alloc_calls_per_op`, `sized_delete_calls_per_op`, `null_deletes_per_op`, `observable_capacity_before`, `observable_capacity_after`, `private_capacity_status`).
- **`runs/<run-id>.meta.json`**: `schema_version`, `run_id`, `run_index`, `order_seed`, `started_utc`, `finished_utc`, `duration_sec`, `status` (`"ok"` | `"failed"`), `clock_resolution_ns`, `empty_overhead_ns`, `canary_start`, `canary_end`, `canary_drift_pct`, `loadavg_before`, `loadavg_after`, `power_info`, `thermal_info`, `config` (`samples`, `sweep_samples`, `batch_samples`, `warmup`, `sustained_seconds`, `sustained_batches`, `companion_batches`), `cells[]` (per-cell `measurement_mode`, `batch_size`, `sample_count`, `cell_wall_sec`, `warmup_wall_sec`, `primary_wall_sec`, `companion_wall_sec`, `zero_tick_count`, `zero_tick_fraction`, `warmup_first_half_median_ns`, `warmup_second_half_median_ns`, `batch_verifications_passed`, `batch_verifications_total`, `estimated_peak_batch_bytes`, `observable_capacity_before`, `observable_capacity_after`, `private_capacity_status`, `id_history`, `execution_order_index`, `companion_batch_size`, `companion_sample_count`, `sustained_metrics`).
- **`runs/<run-id>.samples.csv`**: header `run_id,cell_id,mode,batch_size,sample_idx,elapsed_ns` (integer `elapsed_ns`, unsmoothed, contiguous `0..N-1` `sample_idx` in sample order, exact row-count parity with `meta.json` `sample_count` and `companion_sample_count`).
- **`runs/<run-id>.batches.json`**: mandatory per-run batch verification summaries (`cell_id`, `mode`, `batch_idx`, `ops`, `total_elapsed_ns`, `digest_ok`, `counts_ok`, `expected_work_digest`, `observed_work_digest` — always computed genuinely from observed state, never copied from expected; per-cell record counts must match `meta.json` `batch_verifications_total`).
- **Orchestrator CLI (`benchmarks/run_b1.py`):** Resumable campaigns execute `validate` → `run-alloc` → `run-timed` (×R, supporting `--sweep-samples`) → `write-manifest` → `report`. `report` stays strictly read-only on the run directory and rejects missing `manifest.json`, missing `runs/<run-id>.batches.json`, non-contiguous or truncated CSV observations, or incomplete datasets marked `"complete"`.
- **`summary.json`**: derived statistics, run spreads, paired deltas, resolution flags, D080 status, decision cards, ranked effects, B1.3 cost estimate (split by planned `measurement_mode`, primary vs companion phases, and this-host vs 1 ns reference host), and compact chart payloads (exact CCDF + unsmoothed time-order samples) for regeneration fidelity checks.

Incompatible comparisons (different `schema_version`, `production_baseline_commit`, `seed`, `generator_version`, or mismatched boundary) MUST be rejected by the reporter. Partial datasets marked `"complete"`, datasets missing `runs/<run-id>.batches.json`, or datasets with any removed/duplicated CSV observation MUST be rejected.

---

## 8. Independent Validation Fixtures & Negative Controls

1. **Hand-computed `F=4, L=2` exact & residual (`buy`):**
   - Opposite asks: 2 unit sells at `1000` (IDs `0, 1`), 2 unit sells at `1001` (IDs `2, 3`), 1,020 unit sells across `1002..1127` (126 worse levels).
   - `exact` (`buy 4 at 1001`): `4` executions (`2` at `1000`, `2` at `1001`), `incoming_remaining = 0`, `D = 2`, `R = 0`, `8` private fills, `4` trades, `2` depth updates (both qty `0`), `14` total events.
   - `residual` (`buy 5 at 1001`): `4` executions, `incoming_remaining = 1`, `D = 3`, `R = 1`, `8` private fills, `4` trades, `3` depth updates (`1000 -> 0`, `1001 -> 0`, bid `1001 -> 1`), `15` total events.
2. **Hand-computed sustained cycle:** `66` submissions, `64` executions, `128` fills, `64` trades, `72` depth updates; both book sides and `order_owners_` empty after each half.
3. **Hand-computed `reject_zero_on_unknown`:** `InstrumentId{999}`, `qty = 0` → `RejectReason::zero_quantity`, `1` private rejection, `0` public events, no ID consumed.
4. **Negative controls (must be caught and fail explicitly):**
   - Corrupted resting book state (altered quantity or order ID) fails oracle snapshot comparison.
   - Corrupted execution/event count fails work-count verification.
   - Corrupted work digest fails post-batch verification.
   - Simulated unexpected allocation in a D080 ladder scope fails D080 verification.
   - Malformed JSON, wrong `schema_version`, mismatched commit/seed, and partial dataset claimed `"complete"` are rejected by Python reporter validation.
   - Hand-computed nearest-rank percentile vectors at exact tail-support boundaries (`n = 100, 199, 200, 1999, 2000, 9999, 10000, 99999, 100000`) plus synthetic extreme outlier retention and non-pooling checks.
