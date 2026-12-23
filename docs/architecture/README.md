# I · Architecture

[Guide](../README.md) / Architecture

**The book knows which order traded. The exchange knows who should hear about it.** A single writer processes each submission synchronously.

## Follow a buy for 2 at 100

A seller already has 5 resting at 100. The buyer submits a limit order.

| Step | What happens | C++ source |
| --- | --- | --- |
| Validate | Reject zero quantity first. Find the instrument’s book, then assign an order ID. | [Exchange](../../src/exchange.hpp) |
| Cross | The lowest ask is 100, within the buyer’s limit. Execution uses the resting price. | [OrderBook](../../src/order_book.hpp) |
| Match | Take 2 from the oldest sell. Its remaining 3 stay at the front. Reduce the level total by 2. | [PriceLadder](../../src/price_ladder.hpp) · [PriceLevel](../../src/price_level.hpp) |
| Route | Resolve the resting order’s owner and give both fills the same match ID. Keep the route for the remaining 3. | [Exchange](../../src/exchange.hpp) |
| Record | Store each participant’s private fill, one anonymous trade and the final ask depth of 3. | [Event delivery](../../src/event_delivery.hpp) |

## Where state lives

The exchange owns one book per instrument and a routing table for active orders. Each book owns bid and ask ladders. A sorted map indexes occupied prices. Each price holds a FIFO queue and a running quantity total.

The exchange reuses an execution list between submissions. The recorder owns the events. Read its borrowed views before the next write or clear. The tests take owning snapshots to compare book states across submissions.

[Book contract](../specifications/order-book.md) · [Routing](../specifications/exchange.md) · [Event lifetimes](../specifications/event-delivery.md) · [Ladder diagrams](../decisions/price-ladder.md) · [Operation costs](operation-costs.md)

[Calendar spreads](calendar-spreads.md) are a future design study.

**Next** · [How do we prove the original sell kept its priority?](../correctness.md)
