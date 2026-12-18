---
name: low-latency
description: Use when designing or reviewing a latency-sensitive path in Gojupa.
---

# low-latency

Name the measured path and baseline. Walk it for allocations, copies, blocking, contention, and unbounded work. State which are observed versus suspected. Preserve correctness and propose one measurable change at a time. Don't introduce lock-free code or a new transport without evidence and approval.
