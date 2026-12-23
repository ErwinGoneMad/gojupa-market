# Slice 1 · OrderBook contract

Accepted 2026-12-20 · [D037–D045](../decisions/market-scope.md) · [Frozen acceptance scenarios](first-slice-acceptance.md)

One book owns the resting orders for one instrument. One call applies a validated limit order and completes one caller-owned result. The exchange owns identity assignment, routing and publication. See [domain types](first-slice-domain.md), [ladders](../decisions/price-ladder.md) and [PriceLevel](price-level.md).

## C++ interface

```cpp
struct Execution {
    Price price;
    MatchExecution match;
};

using ExecutionList = std::vector<Execution>;

struct MatchResult {
    OrderId incoming_order_id;
    Quantity incoming_remaining_quantity;
    ExecutionList executions;
};

struct BookSnapshot {
    std::vector<Order> bids;
    std::vector<Order> asks;

    bool operator==(const BookSnapshot&) const = default;
};

class OrderBook {
public:
    void newOrder(const Order& order, MatchResult& result);

    [[nodiscard]] AggregateQuantity depthAt(Side side, Price price) const;
    [[nodiscard]] BookSnapshot snapshot() const;

private:
    PriceLadder bids_;
    PriceLadder asks_;
};
```

`MatchExecution` comes from the level. It holds the resting order ID, executed quantity and resting remainder. The [ladder](../decisions/price-ladder.md) adds the resting price and returns one `Execution` by value. For each fill, read the incoming ID from the enclosing result and the resting ID from `execution.match.resting_order_id`. An isolated `Execution` lacks the incoming identity.

The frozen contract's completed result is available through the output parameter on normal return. The book retains no reference to either argument. The exchange consumes the result before reuse. No callbacks, participant data or publication inside the book.

## One call, one result

The exchange owns a `std::optional<MatchResult>`. It [checks quantity and resolves the instrument](exchange.md) before assigning an ID or invoking the book. A rejection cannot replay an earlier result.

1. On the first valid order, construct the result with the real ID, a zero remainder placeholder and an empty execution list. No ID is reserved. Keep the optional engaged.
2. On every call the book clears the execution list, retaining its capacity, overwrites the incoming ID and initializes a separate `Quantity` remainder from the input. The original order stays unchanged.
3. Match while there is remaining quantity and a crossing price. Record one execution per FIFO match and update the incoming remainder. The book passes a `PositiveQuantity` to the corresponding ladder match operation.
4. Rest any positive remainder at the incoming limit, with the original ID and side. Finish the result even when there were no executions.
5. The exchange consumes all fills and reads final depth before another command can mutate the book. Anything retained past reuse must own its data.

```mermaid
sequenceDiagram
    participant E as Exchange
    participant R as Exchange-owned result
    participant B as OrderBook
    participant P as PriceLadders
    participant L as PriceLevel
    E->>E: Validate and assign ID
    E->>R: Construct once on first valid order
    E->>B: newOrder(order, result)
    B->>R: Reset fields and clear executions
    loop While positive remainder crosses
        B->>P: Match one order at selected extremity
        P->>L: matchFrontOrder(requested)
        L-->>P: Resting ID, fill and remainder
        P->>P: Remove level if exhausted
        P-->>B: Execution at resting price
        B->>R: Append execution
    end
    opt Positive remainder
        B->>P: Rest on incoming side at limit
    end
    B-->>E: Book and result complete
    E->>R: Read executions and remainder
    E->>B: Read depth at each affected level
    B-->>E: Final aggregates including zeros
```

See [operation costs](../architecture/operation-costs.md) for matching, reset and final depth lookup costs.

## Price-time priority

Dispatch once on the incoming side to a private `template<Side IncomingSide>` matching routine. Select the opposite ladder, its best key and the crossing comparison at compile time. Both paths use the same FIFO algorithm. This is a design choice with no measured speed claim.

| Incoming side | Best opposite price | Cross while | Execution price |
| --- | --- | --- | --- |
| Buy | Lowest ask | Limit ≥ ask | Resting ask |
| Sell | Highest bid | Limit ≤ bid | Resting bid |

```mermaid
flowchart TD
    Start["Positive remainder"] --> Cross{"Best opposite price exists and crosses?"}
    Cross -->|No| Rest["Append remainder at incoming limit"]
    Cross -->|Yes| Match["Ladder matches one FIFO front"]
    Match --> Cleanup["Ladder erases level if exhausted"]
    Cleanup --> Record["Book records execution and reduces remainder"]
    Record --> More{"Quantity left?"}
    More -->|Yes| Cross
    More -->|No| Done["Complete result"]
    Rest --> Done
```

A partially filled front keeps its ID and position. The ladder removes exhausted levels even on the last execution. The book queries the best price again before each further match. Never rely on a borrowed reference surviving erasure or insertion.

## Affected levels and observations

The exchange knows the instrument, side and limit from the submission. Fills at the same price are contiguous. While processing every execution in order, identify each distinct price run and read `depthAt` once on the **opposite** side. If the incoming remainder is positive, also read the **incoming** side at its limit, even with no fills. The side is part of the key.

`depthAt` returns the level aggregate or zero for an absent level. A read never creates a level. With the initial map, each lookup costs O(log P) for P occupied levels on that side. Identifying the runs takes O(F) time for F fills and O(1) auxiliary space. Preserve every individual trade and private fill. Publish one final aggregate per affected key under [policy B](price-level.md).

**Illustration.** A buy of 12 at 100 meets sells of 3 and 4 at 99, then 2 at 100. The rest of the ask ladder is empty.

| Observation | Outcome |
| --- | --- |
| Executions in order | 3 at 99, 4 at 99, 2 at 100 |
| Incoming remainder | 3 resting as a bid at 100 |
| Final ask depths | 99 → 0, 100 → 0 |
| Final bid depth | 100 → 3 |

The two fills at 99 produce one depth update. At 100 the bid and ask each need an update. This illustration adds no acceptance scenario or cross-stream ordering guarantee.

`snapshot()` copies `bids_.ordersDescending()` into the snapshot's bids and `asks_.ordersAscending()` into its asks. Both [read-only ranges](../decisions/price-ladder.md#traversal-and-lifetimes) preserve FIFO within each price. Complete traversal before mutation. The returned vectors own every order and remain valid after the book changes or is destroyed. Equality compares ordered values, including identity, side, price and outstanding quantity. The defaulted comparison requires value equality on `Order`. Copying costs O(N) time and space for N resting orders. Use it for diagnostics and acceptance observations outside matching.

## Invariants

Check these properties at successful command boundaries. Execution rules apply to every fill. The table defines observable guarantees without prescribing a full scan on each call.

| ID | Guarantee |
| --- | --- |
| I01 | When both sides exist, the best bid is strictly below the best ask. |
| I02 | Every resting quantity is positive. |
| I03 | Every occupied price level contains at least one order. |
| I04 | Level depth equals the sum of its outstanding FIFO quantities. |
| I05 | Each order sits on its own side under its own price. |
| I06 | Orders at one price retain FIFO priority. |
| I07 | Resting IDs are unique within the book. The exchange supplies unique IDs, including the seed. |
| I08 | A partial fill preserves the resting order's ID and priority. |
| I09 | Each execution uses the resting price. |
| I10 | Executions follow price-time priority and respect both limits. |
| I11 | Every executed quantity is positive. |
| I12 | Incoming quantity equals total executed quantity plus incoming remainder. |
| I13 | For each pre-existing resting order, prior quantity equals fills against its ID plus its final quantity, counting removal as zero. |
| I14 | Quantity and depth arithmetic cannot overflow or underflow. Check before arithmetic that could wrap. |
| I15 | The completed result contains exactly this command's executions, in matching order. |

## Failure boundary

| Condition | Slice 1 behaviour |
| --- | --- |
| Submitted quantity is zero or the instrument is unknown | Exchange rejects privately once. No book call, public event or fill. |
| Unexpected resource exhaustion, unsafe arithmetic or internal invariant violation during application | Stop the simulation. Never publish a partial result or process another order on this state. Reconstruct before restarting. |

C1 permits vector growth. Ladder and FIFO insertion can allocate too. Fail-stop gives no rollback or strong exception guarantee. The exact termination mechanism is an implementation detail. Never convert a partially applied command into a recoverable business rejection.

## Frozen scenario checks

- **A.** After a buy of 2 at 100 against S1 selling 5 at 100, the result has one fill for 2 at 100 against S1 and zero incoming remainder. The snapshot contains only S1 selling 3 at 100. The exchange reads sell depth 3 and routes the reports.
- **B.** For a zero buy, compare independent snapshots before and after the rejection. They must be equal. The only output is the buyer's private rejection.

The [acceptance specification](first-slice-acceptance.md) remains authoritative for all private and public assertions. The [approved fixture](slice-one-fixture.md) translates the two scenarios into checks through the Exchange.
