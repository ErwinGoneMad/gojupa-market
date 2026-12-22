<h1 align="center">Gojupa</h1>

<p align="center">A C++23 exchange simulator for studying price–time priority and low-latency design.</p>

<p align="center">
  <a href="#try-it">Try it</a> ·
  <a href="#i--architecture">I · Architecture</a> ·
  <a href="#ii--correctness">II · Correctness</a> ·
  <a href="#iii--efficiency">III · Efficiency</a>
</p>

```mermaid
flowchart LR
    Client["Scripted client"] --> Exchange
    Exchange --> Book["Order book"]
    Book -->|Match result| Exchange
    Exchange --> Private["Private fills or rejection"]
    Exchange --> Public["Anonymous trade and depth"]
```

A scripted client buys **2 units at 100** from a resting sell of **5**. Each participant gets a private fill. The public feed shows the trade and the **3 units left** at that price.

## Try it

Run both acceptance tests from the repository root with CMake 3.25+, Make, and a C++23 toolchain.

```sh
cmake --workflow --preset acceptance
```

[Setup and offline builds](docs/specifications/slice-one-tooling.md#reproduce-the-foundation-checks) · [Acceptance tests](tests/acceptance/slice_one.cpp)

## I · Architecture

![Sell order S1 starts with 5 units at 100. Two trade at 100 and 3 remain on S1.](docs/architecture/charts/partial-fill.svg)

1. **Validate.** The [exchange](src/exchange.hpp) checks the instrument and quantity before assigning an order ID.
2. **Match.** The [order book](src/order_book.hpp) selects the lowest ask for a buy or the highest bid for a sell. At that price, the [oldest order](src/price_level.hpp) trades first.
3. **Report.** The exchange routes the two private fills, publishes one anonymous trade, then reads the final depth from the book.

## II · Correctness

**Did the original sell keep its place?** Public depth alone can’t tell us. A replacement order for 3 would look identical on the feed. The tests inspect the resting order’s ID as well as the events each participant receives.

| What we check | Buy 2 at 100 | Buy 0 at 100 |
| --- | --- | --- |
| Buyer | Fill for 2 | One private rejection |
| Seller | Fill with the same match ID | No event |
| Public feed | Trade of 2, ask depth of 3 | No event |
| Order book | Only S1 remains, with 3 | Identical to the starting snapshot |

[Read the two scenarios](docs/specifications/first-slice-acceptance.md) · [Inspect the test fixture](tests/support/slice_one_fixture.hpp)

## III · Efficiency

The [price ladder](src/price_ladder.hpp) stores prices in a sorted map. Each level keeps a running total, so reporting depth takes one lookup whether the queue holds one order or a hundred.

| Operation | Cost | How it works |
| --- | --- | --- |
| Select the best price | `O(1)` | Read either end of the map |
| Partially fill the oldest order | `O(1)` | Reduce the front quantity and the level total |
| Read depth at a given price | `O(log P)` | Find the level among P occupied prices on that side |

One order can trigger many executions. The [cost analysis](docs/architecture/operation-costs.md#one-order) follows the work through matching and event delivery. [Slice 1 passed its correctness review](docs/slice-one-status.md). The [benchmark plan](docs/specifications/benchmark-baseline.md) defines how we will measure latency, throughput and allocations.

---

<details>
<summary>Project scope and development</summary>

Gojupa runs in-process. The [network client](https://github.com/ErwinGoneMad/gojupa-clients) is planned. The owner sets the design and approves the tests. AI assists with bounded implementation tasks and independent review.

</details>
