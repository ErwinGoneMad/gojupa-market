---
name: concurrency-review
description: Use when a change touches threads, shared state, atomics, queues, or shutdown.
---

# concurrency-review

Map writers and readers, object lifetime, and the happens-before edge that publishes each shared value. Trace one adverse interleaving and review stop, wakeup, queue-full, and reuse behavior where relevant. Report a concrete failure or missing guarantee. Tests and sanitizers supplement the reasoning.
