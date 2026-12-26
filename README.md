# Gojupa

A single-writer **C++23 exchange simulator**. It matches limit orders by price and arrival time, routes private fills and publishes anonymous trades and depth updates in memory.

![A buy for 2 at 100 matches a resting sell for 5. The original sell remains with 3.](docs/architecture/charts/partial-fill.svg)

| Explore | Engineering question |
| --- | --- |
| [I · Architecture](docs/architecture/README.md) | How can the book match orders without knowing who owns them? |
| [II · Correctness](docs/correctness.md) | How do we prove a partial fill preserves queue priority? |
| [III · Performance](docs/benchmarks/README.md) | Why does the same number of fills take longer across more prices? |

## Why I built Gojupa

I wanted to tackle a technically challenging project with AI coding agents and give myself a way to judge their work. An exchange has concrete obligations. Orders at the same price must fill in arrival order, traders must see their own fills, and the public feed must preserve anonymity.

My [framework for working with AI agents](docs/README.md#how-i-work-with-ai-agents) starts with those obligations. I define the business rules and approve the acceptance tests. Agents work within written constraints, reproduce failures and show what changed. I review the evidence before merging. Performance claims get a separate benchmark with a defined workload.

## Try it

Run the two acceptance scenarios from the repository root with CMake 3.25+, Make and a C++23 toolchain.

```sh
cmake --workflow --preset acceptance
```

[Setup and offline builds](docs/specifications/slice-one-tooling.md#reproduce-the-foundation-checks) · [Test source](tests/acceptance/slice_one.cpp) · [Documentation](docs/README.md)

## Current scope

[Slice 1](docs/slice-one-status.md) and the [first benchmark campaign](docs/benchmarks/b1-3-baseline.md) are complete. A scripted caller drives the exchange in this repository.

The [next milestone](docs/specifications/protocol.md) is to run the same trade and rejection scenarios through a stateful client in process. Network sessions and cancellations remain [future work](docs/decisions/deferred.md).

[MIT License](LICENSE)
