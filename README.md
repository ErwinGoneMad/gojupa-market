# Gojupa

A C++23 exchange simulator built to study low-latency design without trading correctness for speed. It runs in-process: a scripted client submits limit orders, the book matches them by price and arrival order, and the exchange reports the results.

**One trade.** A buy of 2 at 100 meets a resting sell of 5. Buyer and seller get private fills; the original sell stays on the book with 3. Everyone else sees the anonymous trade and updated depth.

```mermaid
flowchart LR
    Client["Scripted client"] --> Exchange
    Exchange --> Book["Order book"]
    Book -->|Match result| Exchange
    Exchange --> Private["Private fills or rejection"]
    Exchange --> Public["Anonymous trade and depth"]
```

## Try it

From the repository root, with CMake 3.25+, Make, and a C++23 toolchain:

```sh
cmake --workflow --preset acceptance
```

The two tests cover the trade above and a zero-quantity order that must leave the book unchanged. See [setup and offline build notes](docs/specifications/slice-one-tooling.md#reproduce-the-foundation-checks).

## Go deeper

- [Follow an order through the C++ code](docs/slice-one-status.md#read-the-code-in-order)
- [See the same tests fail before matching and pass unchanged after](docs/slice-one-status.md#evidence-before-matching)
- [Browse the docs](docs/README.md) · [Client repository](https://github.com/ErwinGoneMad/gojupa-clients)

**Scope:** In-process matching and reporting are implemented. The network client and latency benchmarks are deferred. The project uses AI for bounded implementation and independent review; the owner sets the design and approves the tests.
