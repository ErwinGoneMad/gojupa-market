# III · Performance

[Guide](../README.md) / Performance

**For a buy with 64 executions, spreading the fills over 64 prices raised median exchange time from 2.625 to 7.250 µs.** The execution count alone misses much of the work.

## Hold fills constant and vary prices

Each row starts with 128 occupied prices and 1,024 resting orders. The incoming buy fills exactly. Values are medians of five run-level estimates, with 100,000 samples per run per case.

| Prices touched | Book p50 | Exchange p50 | Exchange p99.9 |
| ---: | ---: | ---: | ---: |
| 1 | 0.583 µs | 2.625 µs | 2.875 µs |
| 4 | 0.792 µs | 2.875 µs | 3.250 µs |
| 16 | 1.584 µs | 3.750 µs | 7.042 µs |
| 64 | 4.916 µs | 7.250 µs | 13.333 µs |

Exchange timing includes matching, routing and synchronous recording. The two timing boundaries overlap. More prices also mean more exhausted levels and final depth updates. To isolate the cost of FIFO storage, a useful next experiment would keep the map fixed and change only the queue.

## Throughput is a separate measurement

The balanced workload alternates resting orders and sweeps. Each cycle includes 66 submissions, 64 executions and recorder cleanup. Median throughput reached **11.67 million submissions/s** on one writer. This measures an in-process simulation with no network or queueing delay.

The Apple M1 Pro ran on battery without CPU pinning. Clock resolution was 41 ns. For 114 of 278 cases, the report uses batch means because individual calls were too short to time reliably. The first run’s reference measurement drifted 11.2%. Treat small differences and extreme tails cautiously.

## Explore the evidence

[View the overview](../../benchmarks/b1-3/overview.svg) · [Open the dashboard file](../../benchmarks/b1-3/report.html) and download it for offline use · [Read the analysis](b1-3-baseline.md)

[Measurement contract](../specifications/b1-contract.md) · [Operation costs](../architecture/operation-costs.md) · [Run manifest](../../benchmarks/b1-3/manifest.json) · [Summary data](../../benchmarks/b1-3/summary.json) · [Pilot](b1-pilot.md)
