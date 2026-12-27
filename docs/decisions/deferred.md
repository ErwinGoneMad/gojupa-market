# Deferred work from Slice 1

Updated 2026-12-27 · [Decision register](market-scope.md) · [Exchange](../specifications/exchange.md)

These items are outside the current implementation scope. Each entry describes when to revisit the question. A candidate experiment requires a separate decision before adoption. Keep this list current when deferring work. Move resolved choices to the decision register and link the relevant contract.

## Virtual dispatch

- [S1-03 review](../slice-one-status.md) completed the first audit. The production submission, matching and recording paths use concrete types and a statically selected publisher. No virtual interface needed removal.
- Aim to remove avoidable virtual dispatch from latency-sensitive paths. Consider direct calls, composition and constrained templates. Check object ownership, destruction through base pointers and runtime substitution before changing an interface. Removing the keyword on an override does not remove dynamic dispatch.
- Apply the same review to new proposals. Keep presenting virtual interfaces when runtime selection is useful, alongside a static alternative and the trade-offs. Compare correctness, code size and measured latency before claiming an improvement.

## Publication recovery

Revisit transactional publication, recovery and replay if consumers need all-or-nothing delivery. The [Slice 1 fail-stop policy](../specifications/event-delivery.md) permits a visible prefix of events after a failed delivery. Protecting book mutation alone cannot retract an event already received.

## Event consumers

Revisit multiple destinations when another consumer is needed. A recorder, counter, journal, queue or network adapter can have different permissions, lifetimes and failure policies. Decide how to isolate slow consumers and prevent private payloads from entering public-only destinations before adding fan-out.

## Exchange rules

Only zero quantity and an unknown instrument are business rejections in the [submission contract](../specifications/exchange.md). A negative quantity cannot be represented by the unsigned domain type. A future adapter must check signed or textual input before conversion.

| Deferred rule | Revisit when |
| --- | --- |
| Tick-size validation, price precision and rounding | Product specifications define the quotation grid and treatment of off-tick prices. |
| Price limits | A reference price, bands and breach policy exist. |
| Participant permissions | Trading, quoting, administration and session identities have defined rights. |
| Self-trade prevention | Ownership groups and the action to take on a self-cross are defined. |
| Risk checks | The exchange's responsibilities for exposure, positions, margin, clearing and limits are agreed. |
| Market trading state | Sessions, halts, expiry, resets and the virtual clock affect order eligibility. |

If validation grows beyond the private exchange method, assess a dedicated validator. Define deterministic precedence and observable rejection effects for each new rule.

## Matching, identity and transport

| Area | Deferred decision or experiment |
| --- | --- |
| Order lifecycle | Cancellation, amendment priority, additional order types and time in force. Revisit FIFO storage and order indexing when arbitrary removal is required. |
| Book observation | Add best bid, best ask, order counts or direct ID lookup only for a concrete consumer. The current snapshot is sufficient for the two acceptance cases. |
| Private report extensions | Revisit cumulative executed quantity if reconciliation requires history across commands. Decide whether individual reports need distinct IDs for delivery or replay. A shared `MatchId` alone cannot distinguish the two fills. |
| Public trade identity | Decide whether an external feed needs its own trade identifier when specifying market data. The current `MatchId` stays private. |
| Identifiers | Decide persistence across restarts, ordering or extra hash operations when required. Define participant-scoped client references, uniqueness windows and mapping before supporting retries. |
| Client and wire | [Validate the client in process](../specifications/protocol.md) and establish a client baseline before implementing binary framing and TCP. Decide public feed distribution separately. |
| Recovery and publication | Define lost-reply handling, deduplication, status lookup, replay, reconnect, retry safety and cross-stream ordering before making delivery guarantees. Distinguish external snapshots and incremental feeds from book diagnostics. |
| Concurrency | Establish arrival sequencing, single-writer boundaries and publication lifetimes before adding threads, queues or atomics. Revisit ID synchronization only if writer ownership changes. |
| Broader market | Resume [product work](../specifications/gor3m.md) for fixing aggregation, quotation, tick economics, listing, expiry, settlement and scenario restoration. Resolve multi-book coordination, calendar spreads, implied liquidity, direct versus implied priority and any pro-rata or venue-specific rules separately. |

## Test backlog

[S1-04](../slice-one-status.md#closeout-evidence) covers the three [proposed scenarios](../correctness.md#three-component-tests), including validation precedence, multi-level sweeps, FIFO, residuals and ID continuity after rejection.

D108 · The [initial acceptance fixture](../specifications/slice-one-fixture.md) contains A and B only. Authorize the following separately. Select component tests where the guarantee is internal.

| Priority | Candidate checks |
| --- | --- |
| High · Matching | Explicit non-crossing submission against an occupied opposite side |
| High · Lifecycle | Route cleanup, reused result isolation and reentrant submission |
| High · Arithmetic | Quantity and aggregate boundaries, exact exhaustion and unsafe arithmetic |
| Medium · Identity | Order and match ID exhaustion |

Property tests, differential testing and fuzzing remain future work. Defer a level order count until a consumer needs it. The read-only FIFO range already covers observation. Revisit dynamic instrument listing, decimal parsing and literals with their respective product and protocol requirements.

## Allocation and latency

After Slice 1, use [separate measurement boundaries](../architecture/operation-costs.md#benchmark-design) to establish which operations allocate or free storage, including spillover from result reuse, routing and recording. Revisit strict engine-wide allocation freedom only with measured demand, explicit capacity and a failure policy. Keep D080 in force for ladder reads and matches. Reconsider sentinel prices only if observation costs justify a study and the entire signed price domain remains supported.

## Storage and performance experiments

Keep [B1.3](../benchmarks/b1-3-baseline.md) as the market baseline. Revisit these optimizations when a client workload exposes a bottleneck or a performance target justifies an experiment.

When comparative benchmarks require multiple ladder types in one executable, introduce a `BasicOrderBook<Ladder>` constrained by [PriceLadderLike](price-ladder.md). Keep the existing `OrderBook` name for the baseline specialization. Run the same behavioral suite against each candidate before comparing latency. Cover empty state, price and FIFO priority, partial fills, level exhaustion, depth and traversal. This work adds no scenarios to the frozen Slice 1 suite.

Establish correctness first. Compare candidates with the same workload and report allocations, memory use and latency separately. No speed advantage is assumed.

| Baseline | Follow-up |
| --- | --- |
| Active routes in `std::unordered_map` | First compare `boost::unordered_flat_map`. Later investigate compact vector or paged sparse designs. Direct indexing grows with historical IDs and erasure can shift identities. |
| Hash registry owning books by value | Evaluate dense instrument indexing if registry lookups become significant and a stable mapping exists. |
| [Map ladder and deque FIFO](price-ladder.md) | Compare flat, dense tick-indexed or double-ended priority structures against the same ordering, depth and lifetime requirements. Revisit compile-time side dispatch if code size or complexity warrants it. |
| [C1 reusable owning result](../specifications/order-book.md) | Compare C2 borrowed execution views, a fresh owning vector, small-buffer storage and move-based reuse. Consider fixed capacity, PMR, arenas, pools or direct writes into reserved ring slots only with explicit exhaustion and lifetime rules. |
| Fail-stop on resource or invariant failures | Investigate policy C for recoverable exhaustion. Preflight execution storage, ladder nodes and FIFO insertion before a non-throwing commit. Reserving vector capacity alone is insufficient. |
| Controlled in-process fixture | Design benchmark workloads separately from correctness tests. Historical data, live feeds, load time and round-trip measurements belong to separate studies. |

The [frozen scenarios](../specifications/first-slice-acceptance.md) remain the implementation boundary.
