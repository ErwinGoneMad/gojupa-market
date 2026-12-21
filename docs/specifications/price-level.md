# Slice 1 — PriceLevel and publication policy

[D034–D036 and D081–D084](../decisions/market-scope.md) · [Book diagrams](../decisions/price-ladder.md) · [Frozen acceptance scenarios](first-slice-acceptance.md)

## FIFO and mutation boundary

Use a private `std::deque<Order>` for FIFO storage. Appending and removing the front fit Slice 1. Revisit this choice when arbitrary cancellation enters scope. The level alone updates the queue and aggregate. The book selects the correct side and price.

### Accepted C++ interface · Session 12

```cpp
struct MatchExecution {
    OrderId resting_order_id;
    PositiveQuantity executed_quantity;
    Quantity resting_remaining_quantity;
};

class PriceLevel {
public:
    void addRestingOrder(Order order);
    [[nodiscard]] MatchExecution matchFrontOrder(PositiveQuantity requested);

    [[nodiscard]] AggregateQuantity totalQuantity() const noexcept;
    [[nodiscard]] bool empty() const noexcept;
    [[nodiscard]] ReadOnlyOrderRange auto orders() const;
};
```

- `addRestingOrder` appends one order and increases depth by its outstanding quantity.
- `matchFrontOrder` requires a nonempty level. Execute the smaller of the request and front quantity. Reduce depth once. Preserve identity and priority on partial fill, and remove an exhausted front. The result reports the resting order's remainder.
- An attempted match on an empty FIFO is an internal invariant violation. Apply fail-stop in all builds. Matching an existing front must satisfy [D080](../decisions/price-ladder.md#allocation-boundary).
- `totalQuantity()` returns zero for an empty level. Use [checked arithmetic](first-slice-domain.md#checked-arithmetic) before a quantity could wrap.
- The book controls the loop and preserves execution order in one completed result. The level never publishes. The [OrderBook contract](order-book.md) defines result reuse and the failure policy.

### Accepted FIFO observation · D071–D072

`orders()` returns a lazy, read-only range over the entire FIFO, from the oldest resting order to the newest. An empty level yields an empty range. Observing the queue leaves its orders, priority and aggregate unchanged. The [range contract](../decisions/price-ladder.md#traversal-and-lifetimes) defines the lifetime of each `const Order&`. Both ladder directions use this same FIFO order.

## Policy B — individual executions and final depth

For each incoming command, preserve every fill for the affected participants and publish one anonymous trade per execution. Publish one final aggregate per affected (instrument, side, price), even when several fills touch the same level. Read depth from the authoritative book after matching and before another command can mutate it. The public feed omits private identifiers.

```mermaid
flowchart TD
    A["Buy 12 against asks of 5, 10 and 20 at 100"] --> B["Match 5, then 7"]
    B --> C["Completed book result"]
    C --> D["Private fills for each participant"]
    C --> E["Public trades of 5 and 7 at 100"]
    C --> F["Read final ask depth at 100"]
    F --> G["One public depth update of 23"]
```

The buyer receives two fills. The first two sellers receive one each. Depth moves from 35 through 30 to 23. Publishing only 23 preserves the final book state while avoiding an intermediate depth message. Aggregating the trades into a single print of 12 would lose execution granularity.

This example illustrates the policy. It adds no frozen test, cross-stream delivery guarantee or wire format. A rejected zero-quantity command still produces only the submitter's private rejection.
