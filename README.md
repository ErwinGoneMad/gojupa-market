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

## I · Architecture

The [exchange](src/exchange.hpp) knows who submitted each order. The [order book](src/order_book.hpp) knows which order trades next. It takes the lowest ask for a buy or the highest bid for a sell, then fills the oldest order at that price.

In the opening trade, the sell keeps its place at the front of the [queue](src/price_level.hpp). The book returns one execution. The exchange uses it to send each participant a private fill and publish an anonymous trade, then reads the final depth from the book.

## II · Correctness

A public depth of 3 could also come from replacing the original sell with a new one. That would lose its priority. The [acceptance tests](tests/acceptance/slice_one.cpp) check the order ID inside the book as well as what each participant sees.

- **Buy 2 at 100.** Both fills share a match ID. The public feed shows a trade of 2 and an ask depth of 3. The original sell is the only order left.
- **Buy 0 at 100.** The buyer receives one private rejection. The seller and public feed receive nothing. The book snapshot stays identical.

## III · Efficiency

The [price ladder](src/price_ladder.hpp) stores occupied prices in a sorted map. Each price level maintains its total quantity as orders fill. With 100 orders queued at the same price, reporting depth still takes one lookup and one read.

For **P** occupied prices on a side, selecting the best price and reducing the front order each take **O(1)**. Looking up the final depth by price takes **O(log P)**. An incoming order can fill against many resting orders, so its total cost also depends on how many executions it produces.

The [operation counts and benchmark design](docs/architecture/operation-costs.md) cover matching, routing, and event recording. Latency and throughput measurements are still pending.

---

Gojupa currently runs in-process. The [network client](https://github.com/ErwinGoneMad/gojupa-clients) is planned. The project uses AI for bounded implementation and independent review. The owner sets the design and approves the tests.
