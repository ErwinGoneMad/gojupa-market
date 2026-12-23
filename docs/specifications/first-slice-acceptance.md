# First-slice acceptance specification

**Frozen scope.** The two scenarios and the in-process ownership boundary require owner approval to change. See the [executable cases](../../tests/acceptance/slice_one.cpp) and [exchange contract](exchange.md). Wire formats remain outside this contract.

## Fixture, reset independently for each scenario

One instrument. Seller A has one known resting limit sell, S1, for 5 units at price 100. Buyer B is a different participant. Set up the seed before capturing scenario outputs; startup events are not part of either assertion.

## A. A buy for 2 partially fills the resting sell

**When** B submits a limit buy of 2 at 100:

- B receives its private fill for 2 at 100 and has no remaining buy quantity. A receives its own private fill for 2 at 100. Do not send either participant's private report to the other.
- The book still contains **S1**, the original sell, with 3 remaining at 100. No replacement sell or residual buy appears. Check the original identity through a book-level observation, not through the public output.
- The public output contains the trade of 2 at 100 and displayed sell depth of 3 at 100. Neither includes private client or order identifiers. Displayed depth is the aggregate displayed quantity at that price; it cannot establish that the original order survived.

**Wrong result this catches:** deleting S1 and inserting a new sell for 3 leaves public depth correct but fails the book assertion.

## B. A zero-quantity buy does not mutate the book

**When** B submits a limit buy of 0 at 100:

- B receives exactly one private rejection. A receives no report for this submission.
- No fill, trade, or public update is emitted.
- The book is unchanged compared with its pre-submission state: same resting orders, identities, prices, and quantities. Compare observable book state, not object bytes.

**Wrong result this catches:** returning the correct rejection while removing or altering S1 still fails.

## In-process boundary agreed in call 3

- **Book:** owns resting orders and matching state. It deals in order IDs, not client identities or sessions. Applying an order completes the book update before returning one typed result that can carry several fills. Each fill carries the affected order IDs, price, and quantity. The book does not call back or publish messages.
- **Exchange:** owns the books and the order-to-client routing information. It can resolve the incoming order and the seeded resting order to their respective participants. It turns the completed result into private notifications and public market events.
- **Depth:** after the match, the exchange reads the new aggregate depth at affected prices from the same authoritative book before the next order can change that state. It does not derive aggregate depth from one order's remaining quantity or keep a second book. For example, 3 remaining on one order plus another order of 4 at that price gives public depth of 7. That is an illustration, not an extra frozen scenario.
- **Test boundary:** the first behavioral tests can submit directly to the in-process exchange. The actual client, network, and wire encoding are separate work. Concrete C++ signatures, types and test harness still need to be designed before an agent writes tests.

## Frozen design diagrams

These are the current slice-one views. The arrows below show logical dependencies, not wire messages or a promised delivery order across outputs.

### Component and ownership view

```mermaid
flowchart LR
    Driver["Scripted test acts as client"] -->|"submit order"| Exchange["Exchange: owns books and order-to-client routing"]
    Exchange -->|"apply order by ID"| Book["Book: owns matching state and resting orders"]
    Book -->|"return completed typed result"| Exchange
    Book -->|"read authoritative aggregate depth"| Exchange
    Exchange -->|"route private reports"| Private["Affected client views"]
    Exchange -->|"publish market facts only"| Public["Public event output under test"]
```

### Valid order: match, then observe and publish

```mermaid
sequenceDiagram
    participant Driver as Scripted test
    participant Exchange
    participant Book
    participant Private as Private reports
    participant Public as Public events
    Note over Exchange,Book: Seed S1 as sell 5 at 100 and route S1 to seller A
    Driver->>Exchange: Buyer B submits buy 2 at 100
    Exchange->>Book: Apply buy by order ID
    Note over Book: Match 2 at 100, preserve S1 with 3 remaining
    Book-->>Exchange: Return typed outcome with affected order IDs and fill
    Exchange->>Book: Read displayed sell depth at 100
    Book-->>Exchange: Aggregate depth is 3
    Exchange-->>Private: Separate fills for buyer B and seller A
    Exchange-->>Public: Trade 2 at 100 and sell depth 3 at 100
    Note over Public: No private client or order identifiers
```

### Invalid order: reject without book mutation

```mermaid
sequenceDiagram
    participant Driver as Scripted test
    participant Exchange
    participant Book
    participant Private as Private reports
    participant Public as Public events
    Note over Book: Before submission, S1 is sell 5 at 100
    Driver->>Exchange: Buyer B submits buy 0 at 100
    Exchange-->>Private: One rejection for B only
    Note over Book: After submission, book equals its prior state
    Note over Private,Public: No fill, other private report, trade, or public update
```

## Test and implementation boundary

Before implementing matching, turn both cases into reviewable tests. Confirm each fails on its intended behavior, not on unrelated setup, and rerun the same tests unchanged after implementing. Any proposed change to an approved assertion goes back to Erwin separately.

This does not choose containers, message encoding, ACK shape, cross-stream delivery order, multicast, retry/reconnect, or benchmark design.
