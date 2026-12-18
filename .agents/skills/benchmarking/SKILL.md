---
name: benchmarking
description: Use when designing, running, or reviewing a Gojupa benchmark.
---

# benchmarking

State the metric, timing boundaries, environment, seed, load pattern, and baseline. Separate startup from steady-state; for round trips use one client-side clock. Record throughput, latency percentiles, timeouts and rejects as applicable, and compare the same workload. Keep CI timing diagnostic, not a latency claim or gate.
