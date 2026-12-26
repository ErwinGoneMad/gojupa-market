# Market scope and decision register

Accepted on 2026-12-20. Phase 01 remains open.

Gojupa will simulate an anonymous, continuous exchange for short-term interest rate futures. Participants can trade individual maturities and, eventually, the price difference between maturities. The design challenge is to let those markets share liquidity without filling the same order twice.

## Accepted direction

| ID | Choice | Consequence |
| --- | --- | --- |
| D001–D002 | Continuous central limit order book | Incoming orders can execute against resting interest during continuous trading. Session schedules remain open. |
| D003–D006 | Multiple participants and instruments, participant-supplied liquidity, anonymous counterparties | The exchange knows whom to notify. Public data must preserve anonymity. A test fixture may seed liquidity. |
| D007 | Price priority, then FIFO at equal prices | Define how the exchange orders arrivals and which amendments reset priority before extending matching. Direct versus implied priority remains open. |
| D008 | [Typed messages in process, then custom binary frames over TCP](../specifications/protocol.md) | Validate and benchmark the client before adding a network connection. This supersedes the earlier FIX 5.0 choice for private trading. |
| D009–D011 | Modern C++, composition and replaceable components | Use type aliases where they centralize a real choice. Specify ownership, ordering, invalidation and complexity before swapping containers. No specific container or dispatch mechanism selected. |
| D012–D013 | Agree contracts and tests before implementation, benchmark optimizations and record design decisions | Keep correctness and performance evidence separate. Follow the [repository rules](../../AGENTS.md). |
| D014–D016 | Short-term interest rate futures on a synthetic overnight benchmark | Define the economics of one contract before choosing its data representation. |
| D017 | Calendar spreads between maturities of the same product | A spread fill commits both legs together. A partially filled spread still needs both legs for every filled unit. |
| D018 | Implied IN and OUT as long-term capabilities | [Linked books](../architecture/calendar-spreads.md) can draw on the same resting interest. A future design must reconcile competing claims on it. |

## Why this market

Independent equity-like books would give us a simpler first product. Futures let us keep a small outright book while adding a concrete reason to coordinate books later. Listed options would introduce a strike dimension and many more instruments before we need them. A synthetic benchmark lets us define reproducible examples while leaving benchmark generation and settlement rules for a separate decision.

Direct spread orders alone would simplify matching. Implied pricing makes liquidity available across maturities at the cost of tracking which orders support each quote. Revisit the scope if the product needs to replicate a particular venue, or if our proposed rules cannot give a deterministic account of every fill.

## Scope boundary

The [frozen first slice](../specifications/first-slice-acceptance.md) still governs implementation. Its two in-process cases exercise one instrument. Neither the fixture price of 100 nor its quantity units define the futures contract. No multi-book coordination, wire transport or new tests are authorized by this decision.

**D019 remains open.** Pro-rata is a possible later allocation rule. **D020 remains open.** CME Globex and Eurex T7 are useful references. Gojupa has adopted no venue's complete rulebook.


## Product decisions accepted 2026-12-20

| ID | Choice |
| --- | --- |
| D021 | Name the synthetic benchmark GOR and the three-month future GOR3M. |
| D022 | Use a constant annual overnight rate, configurable at scenario startup with a 4.00% default. |
| D023 | Use quarterly IMM dates in March, June, September and December. Name each contract for the start of its reference quarter. |
| D024 | Advance virtual time explicitly, independently of wall-clock time. |

A constant rate makes scenarios repeatable but removes uncertainty about future fixings. Revisit historical replay or stochastic rates when scenarios need changing expectations. A real-time clock would tie expiration to machine uptime or require catching up after downtime. Revisit automatic advancement for live sessions.

See the [GOR3M conventions and dated examples](../specifications/gor3m.md).

## Slice 1 decisions — 2026-12-20

| ID | Choice | Reason |
| --- | --- | --- |
| D025 | Pause Phase 01 product work. Keep Slice 1 in-process with a scripted caller. | The two frozen scenarios need no buffers, wire protocol, networking, benchmark or clock. |
| D026 | Use distinct tagged identifiers. Defer client order references. | Exchange order identity survives partial fills without exposing participant identity to the book. |
| D027 | Use signed fixed-point prices with a shared scale and separate instrument ticks. | Exact comparisons allow book storage to change independently. Revisit six decimal places if product precision requires it. |
| D028 | Validate quantity at the exchange. Distinguish zero-capable input, positive book quantity and wider aggregate depth. | Reject zero privately before mutation while allowing a fully filled order to disappear. |
| D029 | Use one order type for accepted incoming and resting orders. | Both carry the same identity and current outstanding quantity. Revisit separate types if resting state acquires distinct invariants. |

The [domain record](../specifications/first-slice-domain.md) links to the submission API settled in D046–D053.

## Slice 1 book structure — 2026-12-20

[Price ladder and FIFO diagrams](price-ladder.md)

| ID | Choice | Reason |
| --- | --- | --- |
| D030 | Two side-agnostic ascending ladders per book | The book selects the maximum bid and minimum ask. |
| D031 | Wrap `std::map<Price, PriceLevel>` by composition and check the wrapper with a concept | Keep the initial storage replaceable without exposing map iterators or relying on reference stability across structural mutations. |
| D032 | Maintain aggregate quantity incrementally in each FIFO level | A known level can report depth in constant time. |
| D033 | Keep price on the ladder key and the order. Omit a separate price field on the level. | The level only needs FIFO priority and quantity accounting. |

## Slice 1 matching and publication — 2026-12-20

[PriceLevel contract and example](../specifications/price-level.md)

| ID | Choice | Reason |
| --- | --- | --- |
| D034 | Use a private `std::deque<Order>` per price level. | FIFO insertion and removal at the ends suit the current scope. |
| D035 | Match one front order per call on a nonempty level. Keep all queue and depth mutations inside the level. | Preserve FIFO and aggregate consistency while the book orchestrates matching. |
| D036 | Policy B preserves individual fills and public trades, with one final depth update per affected level per command. | Retain execution detail and avoid publishing intermediate depth. |

## Slice 1 OrderBook — 2026-12-20

[OrderBook contract and diagrams](../specifications/order-book.md)

| ID | Choice | Reason and trade-off |
| --- | --- | --- |
| D037 | Accept a validated `const Order&` and track a separate `Quantity` remainder. | Preserve the submitted values and allow a zero remainder while every stored order stays positive. |
| D038 | Compose `Execution` from resting price and `MatchExecution`. Share the incoming ID once per result. | Each fill resolves both IDs through its enclosing result. Detached executions require that context. |
| D039 | Derive affected levels from contiguous runs of execution prices and any incoming remainder. | Avoid a second collection. The exchange depends on ordered fills and reads actual depth on the correct side, including erased levels. |
| D040 | Cross inclusively at the resting price in price-time order, erase empty levels immediately and rest any remainder at its limit. | The incoming limit bounds execution. Better resting prices benefit the incoming order. |
| D041 | Dispatch once to a private matching routine templated on incoming side. | Share one algorithm and make side choices local. Revisit runtime selection if complexity or measured code size warrants it. |
| D042 | C1. The exchange owns a reusable `MatchResult` with a vector. The book resets and fills it through an output parameter. | Retain capacity. The result is complete on normal return and must be consumed before reuse. Large commands can increase retained capacity. |
| D043 | Lazily engage `std::optional<MatchResult>` at the exchange on the first valid order. | Use a real ID without a sentinel or default construction. Reuse the same object thereafter. |
| D044 | Expose `depthAt` and an owning, priority-ordered `snapshot()` alongside `newOrder`. | Observe aggregate quantity and resting identity separately. Pay the full copy cost only on request. |
| D045 | Apply I01–I15 and fail-stop on resource exhaustion or invariant failure. | No rollback machinery in Slice 1. Discard failed state before restarting. Business rejection stays recoverable at the exchange. |

### Deferred experiments

- **Result C2** would return a view over an exchange-owned execution buffer. Compare it with C1 after establishing correctness. A borrowed view expires on reuse and introduces a lifetime obligation.
- **Failure policy C** would preflight resources and commit without throwing. Revisit if the simulation needs to recover from exhaustion. Cover execution storage, ladder nodes and FIFO insertion before promising recovery. Rollback would instead need to undo mutations safely.

Neither experiment is part of Slice 1.

## Slice 1 Exchange — 2026-12-21

[Exchange contract](../specifications/exchange.md) · [Deferred work](deferred.md)

| ID | Choice | Reason and trade-off |
| --- | --- | --- |
| D046 | Exchange orchestrates validation, IDs, book selection, participant routing and publication. | Matching stays independent of participant identity and event delivery. |
| D047 | Pass `ParticipantId` separately from `const NewOrderRequest&`. | Group the trade instructions and allow zero before validation. Keep one accepted `Order` type. |
| D048 | Return `std::expected<OrderId, RejectReason>` from `newOrder`. | Give the caller a receipt without exposing other participants' reports or generating a second rejection. |
| D049 | Dedicated non-copyable, non-atomic generator. Start at zero and increment exchange-wide on acceptance only. | One writer gives a deterministic sequence. Retire completed IDs and stop before wraparound. |
| D050 | Use `std::unordered_map<OrderId, ParticipantId>` for active routes. | Memory need follows resting activity instead of the highest historical ID. Benchmark flat hashing later. |
| D051 | Register only positive incoming remainders. Retain partial resting routes and erase fully filled routes after preparing their reports. | The incoming participant is already known. At boundaries routes correspond exactly to resting orders. |
| D052 | Own books by value in `std::unordered_map<InstrumentId, OrderBook>`. Support hashing for instrument and order IDs. | Resolve the instrument explicitly with one lookup. The fixture still has one instrument. |
| D053 | Private `validateOrder` returns a positive quantity and borrowed book or a rejection. Check zero before unknown instrument. | Deterministic precedence, one lookup for positive quantities and no ID allocation on failure. |

## Slice 1 private reports — 2026-12-21

[Exchange contract](../specifications/exchange.md) · [Deferred report and feed features](deferred.md)

| ID | Choice | Reason and trade-off |
| --- | --- | --- |
| D054 | Separate fill and rejection records. Derive `isFilled()` from the remaining quantity. | Each owner sees its own order state after the fill. Rejections precede identity assignment. |
| D055 | Exchange assigns one private `MatchId` per execution and shares it between the two fills. | Correlate both sides without exposing the other order ID or changing the book. |
| D056 | Generalize D049 with a constrained `SequentialIdGenerator<Id>` and independent order and match instances. | Reuse sequence and exhaustion rules while keeping both identity types and their counters separate. |

## Slice 1 events — 2026-12-21

[Exchange contract](../specifications/exchange.md) · [Post-slice dispatch review](deferred.md)

| ID | Choice | Reason and trade-off |
| --- | --- | --- |
| D057 | Compute incoming remainders with checked subtraction in execution order. Verify the final value against the book. | Preserve intermediate private quantities without expanding the book's execution records. |
| D058 | Publish a trade with aggressor side for every execution, and absolute final depth per affected level. | Distinguish the initiating side and make removals explicit with zero depth. Keep all private IDs out. |
| D059 | Use separate private and public `std::variant` families. | Preserve the distinction between recipient-specific and public payloads while grouping related events. |
| D060 | Inject a sink through a constrained template. | Let different delivery implementations satisfy a shared contract. D061 fixes the template placement. Composition for additional consumers remains open. |

## Slice 1 event delivery — 2026-12-21

[Publisher and recorder contract](../specifications/event-delivery.md) · [Deferred recovery and consumers](deferred.md)

| ID | Choice | Reason and trade-off |
| --- | --- | --- |
| D061 | Keep Exchange concrete. Select `BasicEventPublisher<RecordingEventSink>` through the `EventPublisher` alias. | Isolate the constrained template at the publication boundary. Recompile to change the alias. |
| D062 | Inject external dependencies by reference. Borrow events synchronously through `const&`. | The fixture controls lifetimes. Anything retained needs its own copy. |
| D063 | Record in two flat vectors. Filter private records lazily, expose a read-only public span and clear both while retaining capacity. | Preserve per-stream ordering with a linear private scan for small fixtures. |
| D064 | Fail-stop on publication failure. | Earlier deliveries may already be visible. No rollback or subsequent submission is safe to assume. |
| D065 | Prohibit reentrant submission with a per-exchange RAII guard. | A nested call could overwrite the reusable result even on one thread. |

## Slice 1 ladder matching — 2026-12-21

[Price ladder contract](price-ladder.md) · [OrderBook matching loop](../specifications/order-book.md)

| ID | Choice | Reason and trade-off |
| --- | --- | --- |
| D066 | The ladder owns level insertion, delegates one FIFO match and removes an exhausted level before returning. No mutable level escapes. | The book selects the side and checks the limit. The ladder keeps its occupied keys consistent with FIFO state. |
| D067 | `lowestPrice()` and `highestPrice()` return `std::optional<Price>` by value. | An empty side has no best price. Every representable price remains usable. |
| D068 | `matchLowestOrder` and `matchHighestOrder` return one `Execution` by value. | The ladder captures the resting price before erasure and combines it with the level's `MatchExecution`. The book appends the result in matching order. |
| D069 | Matching requires a nonempty ladder and a positive request. Fail-stop on an attempted match against an empty ladder. | The single writer has already observed a crossing price. An empty ladder here indicates an internal invariant violation. |

## Slice 1 ladder insertion and observation — 2026-12-21

[Insertion and traversal](price-ladder.md) · [FIFO observation](../specifications/price-level.md) · [Owning snapshot](../specifications/order-book.md)

| ID | Choice | Reason and trade-off |
| --- | --- | --- |
| D070 | Accept `addRestingOrder(Order order)` by value. The book chooses the side and the ladder uses the order's own price. | A caller cannot supply a conflicting key. T3 chooses the insertion mechanics within the map baseline. |
| D071 | Keep mutation private. Allow short-lived, read-only order references during observation. | Finish traversal before mutation. No mutable order, level or storage handle escapes. |
| D072 | Expose lazy FIFO and price-ordered traversal through the shared `ReadOnlyOrderRange` concept. | Require one-pass access to `const Order&`. Priority, lifetime and laziness remain behavioral obligations. |
| D073 | Materialize the ranges inside `OrderBook::snapshot()` and retain the owning result from D044. | The snapshot survives later book changes. Descending price traversal preserves FIFO within each price. |

## Slice 1 ladder concept — 2026-12-21

[PriceLadderLike contract](price-ladder.md) · [Benchmark follow-up](deferred.md)

| ID | Choice | Reason and trade-off |
| --- | --- | --- |
| D074 | Require default initialization and eight operations through `PriceLadderLike`. | Both sides of a book start empty. The concept checks the expressions used for price discovery, depth, matching, insertion and traversal. |
| D075 | Use `std::same_as` for scalar, optional, execution and void results. Use `ReadOnlyOrderRange` for traversal. | Reject implicit conversions and reference returns for value results. Allow each storage type to choose its range representation. |
| D076 | Select `MapPriceLadder` through the `PriceLadder` alias and check that alias with `static_assert`. Keep `OrderBook` concrete for Slice 1. | Defer a constrained book template until comparative benchmarks need multiple ladder types in one executable. |

## Slice 1 ladder guarantees — 2026-12-21

[Invariants and allocation policy](price-ladder.md#ladder-invariants) · [Operation costs](../architecture/operation-costs.md)

| ID | Choice | Reason and trade-off |
| --- | --- | --- |
| D077 | Apply L01–L12 to every ladder implementation. | Price priority, total depth and resting identity must survive a storage change. |
| D078 | Adopt the map and deque cost targets for price access, insertion, matching, traversal and storage. | Distinguish the work per execution from final depth lookups, result reuse and output. Amortized bounds give no tail latency guarantee. |
| D079 | Keep behavior universal and document complexity per implementation. | A different storage layout can trade slower insertion for faster reads. Compare equivalent workloads after checking behavior. |
| D080 | Require no new dynamic allocation for price and depth reads or matching an existing FIFO front inside the ladder. Allow deallocation during matching and growth on insertion, snapshot creation and C1 result append. | This isolates a measurable property while keeping realistic storage growth in scope. Strict allocation freedom across the entire engine remains deferred. |

## Session 12 design closeout

Approved 21 December 2026 · [Test backlog](deferred.md#test-backlog)

The question numbers below map directly to the owner's 31 approvals. The linked contracts define the details.

### [PriceLevel](../specifications/price-level.md)

| ID | Q | Decision | Rationale or consequence |
| --- | --- | --- | --- |
| D081 | 1 | Remove the dedicated front-order snapshot. | The FIFO range already supports observation. |
| D082 | 2 | Defer the order count accessor. | No Slice 1 consumer needs a separate count. |
| D083 | 3 | Matching an empty FIFO is fail-stop. | A valid ladder match has already established an occupied price. |
| D084 | 4 | Freeze five level operations. | Append, match, total, emptiness and read-only FIFO traversal cover the agreed responsibilities. |

### [Domain types](../specifications/first-slice-domain.md)

| ID | Q | Decision | Rationale or consequence |
| --- | --- | --- | --- |
| D085 | 5 | Use an optional positive-quantity factory. | Only zero fails within the ordinary quantity domain. The Exchange owns the reason. |
| D086 | 6 | Use checked arithmetic operators. | Keep familiar notation and enforce the domain on every operation. |
| D087 | 7 | Restrict arithmetic to the approved typed operations. | Full fills produce a zero-capable quantity. Depth has a wider type. |
| D088 | 8 | Check bounds in every build before arithmetic. | Reject zero at entry. Stop on internal underflow, overflow or impossible positive conversion. |
| D089 | 9 | Support `constexpr` for valid domain operations where practical. | Enable compile-time fixture values and checks. |
| D090 | 10 | Adopt `fromRaw` and checked `fromWhole` for Price. | Keep scaled units distinct from whole points and exclude floating-point construction. |
| D091 | 11 | Use same-type value comparisons. | Order only prices and quantity types. Use equality for IDs, orders and snapshots. |

### [Registration and observation](../specifications/exchange.md)

| ID | Q | Decision | Rationale or consequence |
| --- | --- | --- | --- |
| D092 | 12 | Expose explicit startup registration on Exchange. | The registry owns the books and the fixture can establish its single instrument. |
| D093 | 13 | Return `expected<void, RegistrationError>` from registration. | A duplicate must preserve the book and report a configuration error. |
| D094 | 14 | Register by `InstrumentId` alone. | Defer dynamic listing and product metadata. |
| D095 | 15 | Expose `Exchange::snapshot` by instrument. | Keep book ownership private and provide an independent diagnostic value. |
| D096 | 16 | Return `optional<BookSnapshot>`. | Distinguish an unknown instrument from a registered empty book. |
| D097 | 17 | Keep route and generator state private. | Observe receipts, events and book values. |

### [Fixture](../specifications/slice-one-fixture.md)

| ID | Q | Decision | Rationale or consequence |
| --- | --- | --- | --- |
| D098 | 18 | Seed S1 through normal Exchange submission. | Exercise real identity assignment, resting and routing. |
| D099 | 19 | Verify setup before clearing captured events. | Retain the assigned S1 ID and snapshot. Preserve routes, sequences and book state. |
| D100 | 20 | Use typed fixture constants. | A is participant 1, B is 2, instrument 1, price 100 and quantities 5, 2 and 0. |
| D101 | 21 | Construct one fresh fixture per scenario. | Keep recorder, publisher and Exchange lifetimes ordered and cases independent. |

### [Harness](../specifications/slice-one-tooling.md)

| ID | Q | Decision | Rationale or consequence |
| --- | --- | --- | --- |
| D102 | 22 | Use GoogleTest with CTest. | Use typed assertions and fixtures under the current test runner. |
| D103 | 23 | Use a pinned test-only `FetchContent` dependency with a local source option. | Record the exact pin during setup. Keep production targets independent. |
| D104 | 24 | Separate acceptance, unit and support code under tests. | Create directories only as needed. |

### [Acceptance assertions](../specifications/slice-one-fixture.md)

| ID | Q | Decision | Rationale or consequence |
| --- | --- | --- | --- |
| D105 | 25 | Approve the exact partial-fill assertions for A. | Verify both reports, shared match identity, anonymous output and original S1. |
| D106 | 26 | Approve the zero-quantity assertions for B. | Verify the rejection, absence of other output and unchanged owning snapshots. |
| D107 | 27 | Avoid extra sequencing guarantees. | Verify promised per-stream ordering without imposing cross-stream timing. |
| D108 | 28 | Keep exactly two initial acceptance scenarios. | Track additional checks in the separate backlog. |

### [Implementation and review](../specifications/slice-one-tooling.md)

| ID | Q | Decision | Rationale or consequence |
| --- | --- | --- | --- |
| D109 | 29 | Keep owner approval over public contracts, behavior and targets. | T3 owns private implementation choices and proposes any contract changes. |
| D110 | 30 | Use staged TDD with a separately approved foundation. | Freeze tests, establish a real seed, record meaningful red for each case and rerun unchanged after implementation. |
| D111 | 31 | Require reviewed correctness evidence for completion. | Pass both scenarios, approved component tests, smoke and sanitizers. Resolve invariant issues, check scope and docs, then obtain independent and human review before merge. |
