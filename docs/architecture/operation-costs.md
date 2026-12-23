# Slice 1 · Operation costs

[Lookup by method](#method-index) · [One order](#one-order) · [Benchmark design](#benchmark-design) · [Ladder contract](../decisions/price-ladder.md#ladder-invariants)

**Map + deque · C++23 · 22 December 2026.** D078 sets the ladder targets. The other costs below follow from the current design. No measured latency or throughput is available yet.

![Complexity chart for FIFO, ladder, OrderBook, Exchange and event capture. A method index follows.](charts/operation-costs.svg)

## Method index

| Symbol | Count |
| --- | --- |
| P, N | Occupied prices and resting orders on the relevant side. For the whole book use the larger side's price count and total orders. Use peak P during the command. |
| F, H | Current executions and previous executions still held in the reusable result before reset. |
| D, R | Distinct affected (side, price) keys for this instrument. R is 1 if a remainder rests, otherwise 0. D already includes the resting key when R is 1. |
| I, A | Registered instruments and active routes across the exchange. |
| V, U | Private and public records already in their respective recorder vectors. |

Read log P as log₂(P + 2), including empty sides. Constant work includes fixed-width price comparisons, checked quantity operations, ID hashing and value copies. Average bounds depend on hash distribution. Amortized bounds smooth costs across a sequence. A single slow operation still matters for tail latency.

### Level and ladder

[PriceLevel](../specifications/price-level.md) · [PriceLadderLike](../decisions/price-ladder.md#ladder-invariants)

| Operation | Time | Allocation or state |
| --- | --- | --- |
| Level `empty`, `totalQuantity` | O(1) | Read FIFO emptiness or maintained depth. |
| Level `addRestingOrder` | O(1) | Append can acquire deque storage. |
| Level `matchFrontOrder` | O(1) | Reduce or remove one front. May free a block. |
| Level `orders` | O(number of orders at that price) for a full pass | Lazy read-only FIFO. |
| Ladder `lowestPrice`, `highestPrice` | O(1) | No allocation. The empty result is a normal observation. |
| Ladder `depthAt` | O(log P) | Missing price returns zero without insertion. |
| Ladder `addRestingOrder` | O(log P) | Find or create the level and append. Both paths can allocate. |
| Ladder `matchLowestOrder`, `matchHighestOrder` | O(1) amortized | No new allocation. An exhausted level can release storage. |
| Ladder `ordersAscending`, `ordersDescending` | O(P + N) = O(N) for a full pass | Every present level has at least one order. No owned order copy is required by traversal. |

### Book and identity

[OrderBook](../specifications/order-book.md) · [Exchange](../specifications/exchange.md)

| Operation | Time | Scope |
| --- | --- | --- |
| Reset existing `MatchResult` | O(H) upper bound | Retain capacity. Clearing trivial records can be cheaper. Rejection skips this step. |
| Append one `Execution` | O(1) amortized | Growth can move O(F) records on a single append. |
| `OrderBook::newOrder` after reset, pure rest | O(log P) | No executions. |
| Same, fully executed | O(F) amortized | Includes execution appends and exhausted price removal. |
| Same, match then rest | O(F + log P) amortized | One incoming-side insertion. |
| `OrderBook::depthAt` | O(log P) | O(1) to select the side, then one ladder query. |
| `snapshot` and snapshot equality | O(N) copy, O(N) worst comparison | Copies use O(N) space. Comparison can stop at the first difference. |
| `Exchange::registerInstrument` | O(1) average, O(I) worst | Startup only. May allocate a book or grow the registry. A duplicate preserves the existing book. |
| `Exchange::snapshot` | O(1) average lookup plus O(N) for a present book | Worst lookup O(I). Unknown instrument returns an empty optional. A known book yields an owning copy. |
| `validateOrder` | O(1) zero, O(1) average positive | One registry lookup for positive quantity, worst O(I). |
| Generator `next`, `FillReport::isFilled`, submission guard | O(1) each | One order ID per acceptance. One shared match ID per execution. |
| Active route lookup, insert or erase | O(1) average per operation | Worst O(A). An insertion may allocate or rehash. Only positive resting remainders retain routes. |
| Process executions and identify depth keys | O(F + 1) average | Owner resolution, checked remainders and contiguous price runs. O(1) extra scan state. |
| Read final aggregate depth | O(D log P) | Includes removed levels and a possible new bid or ask. |

### What S1-03 actually scans

[Exchange](../../src/exchange.hpp) walks the completed execution list three times. For F fills the first pass validates F resting routes with `contains` and reconciles quantity before any report. The second pass resolves F owners with `find`, computes per-fill remainders and delivers the reports and trades. The third pass identifies price runs. It reads D − R opposing depths and then R incoming depths.

The [worked sweep](../correctness.md#three-component-tests) has F = 3, D = 3 and R = 1. This gives six explicit route queries, three depth lookups, one residual insertion and twelve recorded events. These counts exclude route changes and the receipt. The extra passes keep the same asymptotic cost. Measure their contribution before changing the validation boundary.

### Delivery and observation

[Event delivery](../specifications/event-delivery.md) · [Public and private payloads](../specifications/exchange.md)

| Operation | Time | Lifetime or growth |
| --- | --- | --- |
| Publisher `publishPrivate` or `publishPublic` | O(1) forwarding plus sink | One synchronous borrow. The recipient stays separate from public payloads. |
| Recorder `publishPrivate` or `publishPublic` | O(1) amortized per append | A capacity change can move O(V) or O(U) existing records. |
| `privateEventsFor` | O(1) to form, O(V) for a full pass | Finding the first match can scan the entire vector. Repeating for two recipients performs two scans. |
| `publicEvents` | O(1) to borrow, O(U) to traverse | Finish observations before a write, reset or destruction. |
| Recorder `clear` | O(V + U) upper bound | Retains capacity. Trivial destruction may be cheaper. |

## One order

![Three executions at two ask prices and one resting bid produce six fills, three trades and three depth updates.](charts/event-costs.svg)

For a successful submission, every fill contributes two private reports and one public trade. The exchange publishes one absolute depth update per affected key. **Total records = 3F + D.** The synchronous receipt is separate. This counts events without imposing a delivery order across streams.

| Command | F | D | R | Private | Public |
| --- | ---: | ---: | ---: | ---: | ---: |
| Accepted, rests without trading | 0 | 1 | 1 | 0 | 1 |
| Frozen A · Buy 2 against S1 selling 5 at 100 | 1 | 1 | 0 | 2 | 2 |
| Frozen B · Buy 0 at 100 | 0 | 0 | 0 | 1 rejection | 0 |
| Three fills at one price, no remainder | 3 | 1 | 0 | 6 | 4 |
| Three fills at three prices, no remainder | 3 | 3 | 0 | 6 | 6 |
| Three fills at three prices, remainder rests | 3 | 4 | 1 | 6 | 7 |
| Worked buy of 12 at 100 above | 3 | 3 | 1 | 6 | 6 |

Only A and B are [frozen acceptance cases](../specifications/first-slice-acceptance.md). A positive order for an unknown instrument also produces a single private rejection.

**Accepted submission through recording** · O(1 + H + F + (D + R) log P) assuming average hash costs and amortized container operations. D counts depth reads. R adds the separate insertion at the incoming price. A sweep with all fills at one price can have D = 1. A sweep across F distinct prices with a remainder has D = F + 1. The H term is a conservative allowance for clearing the earlier result.

**Rejection through recording** · O(1) amortized for zero quantity. An unknown instrument adds an average constant lookup, worst O(I). Either rejection can grow the private vector. No result reset, ID generation, route change or book access occurs.

**Live storage** · O(P + N) per ladder, O(I + A) registry and route entries beyond the books, O(N) per owning snapshot. Track hash bucket counts and execution, private and public vector capacities separately. Capacity can stay high after a large sweep or recorder clear.

## Benchmark design

![Proposed benchmark boundaries, eight controlled comparisons, allocation checks and run metadata.](charts/benchmark-guide.svg)

These experiments are suggestions for later benchmarking. They add no tests or implementation scope.

| Change one variable | Hold steady | What to inspect |
| --- | --- | --- |
| Existing vs new price | Initial P and N | Node and FIFO allocation on insertion |
| Partial fill vs last order removed | One execution and same best price | Level erasure and frees |
| Concentrated vs dispersed fills | Same F, R = 0, same initial P using untouched levels | Final depth reads and exhausted levels |
| Exact fill vs residual | Same resting FIFO and F | Additional insertion, route and depth key |
| Short vs long previous result | Same current book, command and capacity | H and reset cost |
| Warm vs growing buffers | Same logical command and output | Reallocation and high percentiles |
| Small vs large route table | Same local book, vary other instruments | Hash load, collisions and rehashing |
| Short vs long queues | Same P, vary N | Full traversal and snapshot cost |

1. **Name the timed call.** Time the ladder operation, book call including reset, exchange through synchronous recording, or an observation in isolation. Keep seeding, diagnostics and correctness assertions outside the interval. Report recorder clear separately.
2. **Control state.** Replay identical commands with the same seed and equivalent starting books. Check outputs, FIFO identity and depth before comparing speed. Separate cold and warmed runs. Record H and each buffer's starting size and capacity.
3. **Check D080.** Count new allocations and frees independently around ladder operations. Include absent price reads, partial fills, full fills with a successor and exhaustion of the final level. Separate allocation instrumentation from the timing run if it perturbs latency.
4. **Keep comparable evidence.** Save commit, workload, compiler, standard library, flags, CPU, affinity, allocator, clock, warm-up, sample count, repetitions and raw samples. Report p50, p99, p99.9, throughput, allocated bytes, allocation count and frees. Identify failed runs separately. Use enough samples to support any reported tail percentile.

[Deferred work](../decisions/deferred.md)

### Container references

The C++ working draft documents [ordered associative operations](https://eel.is/c++draft/associative.reqmts), [hash table operations](https://eel.is/c++draft/unord.req), [deque end operations](https://eel.is/c++draft/deque.modifiers) and [vector growth](https://eel.is/c++draft/vector.overview). In particular, erasing a known map position is amortized constant while erasing a unique key includes a logarithmic search. Validate the selected implementation and allocator separately.
