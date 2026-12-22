# B1 · What makes an order expensive?

**Decision** · Choose the first optimization experiment, or keep the current design if the evidence is weak. Start with the [closed Slice 1 engine](../slice-one-status.md) at `4877175af5ba3b053b3c92987b62d76e62effa6f`. Record the harness commit separately and verify the production tree matches. Keep [operation costs](../architecture/operation-costs.md#benchmark-design) beside the measurements.

The deliverable is a reproducible C++23 benchmark and an offline, interactive report. Measure the current single-writer simulator. Leave production code, frozen tests, dependencies and default builds unchanged. Use opt-in Release targets. Keep benchmarks out of correctness gates. No network, feed simulation, alternative containers or latency targets in B1.

## Questions before code

| Decision | Controlled comparison | Evidence to inspect |
| --- | --- | --- |
| Should we investigate price storage? | Insert into an existing level versus a new one. Compare one partial fill, full fill with a successor and last order removed. | Latency by occupied prices, allocations and frees. Separate level removal from FIFO turnover. |
| Is the number of fills or distinct prices more important? | For the same fills, sweep one level versus several. Then vary fills at fixed level count. | Book and exchange curves, per-command event counts and tail spread. |
| Should we study reusable buffers? | Exact fill versus residual at fixed fills. Separately compare short and long prior execution lists at equal capacity, then warmed versus growing storage. | Prior size, observable capacity changes, allocations and tail spikes. |
| Is owner routing worth profiling? | Keep the local book and matched IDs stable. Add resting orders on a second registered instrument. | Exchange sensitivity to active routes. Cache footprint also changes. Confirm any suspected bottleneck with a separate profile. |
| Can diagnostics distort a run? | Change FIFO length at fixed prices. Measure snapshot creation and recorder clear separately. | Time and bytes per observation. Keep both outside submission timing. |
| Does D080 hold on this build? | Isolate ladder reads, including misses, and front matches in all three completion states. | Zero new allocations required. Report frees separately and investigate any violation before publishing. |

## Workload card

Use deterministic integer prices and quantities. Publish the exact generator, version, seed (default 42), side, arrival order and fixture digest. Mirror buys and sells. Each isolated sample starts from equivalent state. Prebuild fixtures in bounded batches or rebuild outside the timer. Verify equivalence after every reset. Disclose cache effects and peak memory.

- Default to 64 occupied prices on the resting side, eight unit orders per level. Sweep one variable at a time. Use 1, 16, 64 and 256 prices for scale and 1, 8 and 64 orders per price for observation. Record both prices and order count. Keep total orders constant for the price comparison where feasible.
- Sweep grid · use 1, 4, 16 and 64 executions F. For each F use 1, 4, 16 and 64 touched opposite prices L where L ≤ F. Spread F unit orders equally over the best L prices. Cross exactly through the last. Hold initial occupied prices at 128 and orders at 1,024 using untouched worse levels. Add one unit to the incoming order for the paired residual case. Count its extra same-side depth key separately.
- Isolate previous-result length at the book boundary with 0 versus 64 prior executions and equal reserved capacity. For growth, contrast a fresh result with preallocated storage for the same sweep. For routing, add 0, 1,024 and 65,536 remote orders after local seeding. Record changed ID history. Never infer private capacities or bucket counts. Mark inaccessible values unknown.
- Include zero quantity, unknown instrument and zero on unknown as distinct controls. Keep rejection rates separate from successful orders.
- Sustained throughput · repeat a balanced cycle from an empty book. Rest eight unit sells at each of four ascending prices, then buy 32 at the highest price. Mirror the cycle. End each half empty. Report 66 submissions, 64 executions, 128 fills, 64 trades and 72 depth updates per cycle. Rotate participants deterministically. This synthetic mix gives a reproducible load, with no claim about real venue traffic.

## Timing contract

| Series | Start and stop | What it answers |
| --- | --- | --- |
| Ladder | One named read or match call | Cost of the primitive and D080 coverage |
| Book | Enter through return of `OrderBook::newOrder`, including result reset | Matching and result construction |
| Exchange | Enter through return of `Exchange::newOrder`, including synchronous recording | Caller-visible service time |
| Observation | Snapshot creation through return, destruction separately, or recorder clear alone | Diagnostic overhead |
| Sustained | One timer around complete batches, including recorder clear once per cycle | Single-thread submissions/s and executions/s |

Never subtract percentiles to attribute time. Boundaries overlap. No queuing, open-loop arrival latency or client round trip is measured. Exclude fixture generation, seeding, validation, serialization and charts. Consume outputs observably and verify optimized work survives. Use a monotonic clock, measure empty timing overhead and resolution, retain raw values. If an operation is too short to resolve, report batch means per operation with batch size and suppress individual tails. Separate first-use, growth and steady state.

Run allocation instrumentation separately using the identical traces. Cover ordinary, array, aligned and sized allocation/deallocation paths as applicable. Include positive allocation and free controls, a zero-work control and a coverage statement for unobserved allocators. Record calls, requested bytes and frees per operation. A missing measurement is unknown. A failed control invalidates the run.

## Evidence and budget

1. **Validate** · Reproduce all seven checks. Before timing, replay traces against independently derived expectations for order identity, price-time order, quantities, owners, IDs, rejections, final depth and book state. Check observed work counts and digests against untimed replay after each batch. Use hand-computed fixtures and negative controls for broken state, counts and report inputs. Stop on mismatch.
2. **Pilot** · Run a small complete matrix to estimate runtime, storage, timer overhead and sample viability. Include both directions and every chart. Mark pilot output clearly. Print a full-run cost estimate and resumable commands. Keep large files outside Git.
3. **Measure** · On one quiet host, use an optimized unsanitized build and one writer. Record CPU, OS, compiler, standard library, flags, allocator, clock, affinity if supported, power mode, background load and thermal drift. Warm each steady cell for at least 1,000 calls and check stability. Randomize paired case order within at least five independent process runs. Use equal sample counts per pair. Repeat throughput batches for at least one second each after warm-up.
4. **Report uncertainty** · Start with 10,000 observations per cell per run. Prioritize 100,000 per run for exchange and book sweeps. Show nearest-rank p50, p95, p99 and p99.9 only with at least 100 expected observations in the corresponding upper tail per run. Show raw maxima separately. Report median and range of per-run estimates, all run dots and paired deltas. Keep outliers, disclose failed or interrupted runs and suppress unsupported percentiles. Never average percentiles into a pooled percentile.
5. **Decide** · Rank reproducible effects by absolute cost and relevance to the declared workload. Show whether paired effects retain their direction and exceed run-to-run variation. For each recommendation give the evidence, confounders and a falsifiable next experiment. If results vary materially, repeat or report inconclusive. Keep CI timing diagnostic.

## Visual report

Generate a self-contained HTML file from saved data, with no server, CDN or build required to view it. Also export an overview SVG for GitHub and machine-readable summaries. Label every figure with units, boundary, workload, sample count and run IDs. Use accessible colors, direct labels, readable mobile layouts, keyboard navigation and a table alternative.

| View | Reader question | Presentation |
| --- | --- | --- |
| Overview | Where should we investigate first? | One evidence-backed conclusion per question, paired dot plots with run spread, separate throughput figures |
| Sweep explorer | How much does touching another price cost? | Aligned book and exchange heatmaps of F × L, common scale, percentile selector, impossible cells hatched and missing data marked |
| Tail explorer | Is the slow tail repeatable? | Empirical exceedance probability vs latency with log probability axis, percentile markers and individual run overlays. Show unsmoothed time order to reveal drift. |
| Memory | Which operations grow storage? | Per-operation allocations, bytes and frees beside D080 checks. Separate instrumented and timed runs. |
| Reproduction | Can someone reproduce this point? | Select a cell to reveal the workload, exact command, raw data key, environment and exclusions. Export filtered CSV. |

Persist a versioned manifest, raw integer durations in ns with run, cell and sample order, batch counts and elapsed time, validation results, allocation counters and derived summaries. Give every artifact a stable ID. Reject incompatible comparisons and partial data presented as complete. Test percentile math on known vectors, malformed inputs, missing cells and synthetic outliers. Regenerate from saved files and check plotted values against raw samples. Test offline viewing at desktop and phone widths.

## Delivery sequence

- **B1.1** · Freeze workload definitions, metric boundaries, expected counts, artifact schema and independent test cases. Review before implementing.
- **B1.2** · Implement the opt-in harness, controls and reporter. Run the pilot. Review measurement validity and visualization independently. Fix and rerun affected checks.
- **B1.3** · After pilot review, run the full campaign on the selected reference host. Publish the report, reproduction instructions, limitations and recommendation. A pilot alone cannot establish the baseline.
