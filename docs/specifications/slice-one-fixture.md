# Slice 1 · Acceptance fixture and assertions

Approved 21 December 2026 · [D098–D108](../decisions/market-scope.md) · [Frozen scenarios](first-slice-acceptance.md) · [Test workflow](slice-one-tooling.md)

These are the observable checks approved for the two original scenarios. Keep the original behavioral specification alongside this checklist. Escalate a conflict before editing either contract or a frozen test.

## Setup for each scenario

| Fixture value | Meaning |
| --- | --- |
| `ParticipantId{1}` | Seller A |
| `ParticipantId{2}` | Buyer B |
| `InstrumentId{1}` | The single registered instrument |
| `Price::fromWhole(100)` | Limit and execution price, 100,000,000 scaled units |
| `Quantity{5}`, `Quantity{2}`, `Quantity{0}` | Seed sell, valid buy and invalid buy |

1. Create a fresh fixture. Construct `RecordingEventSink`, then `EventPublisher` borrowing it, then `Exchange` borrowing the publisher. Keep dependencies alive and in place until their borrowers are destroyed. No shared mutable state.
2. Require successful registration of the instrument. Submit A's sell of 5 at 100 through the real [Exchange](exchange.md). Require success and retain the actual returned `OrderId` as S1. Never assume a numeric ID, write directly into the book or synthesize the route.
3. Require an engaged `Exchange::snapshot` for the instrument. Check empty bids and exactly one ask, S1 selling 5 at 100. Retain the owning value for the before/after comparison. Two missing optionals cannot establish an unchanged book.
4. Call `recorder.clear()` after the setup checks. Clear only captured output. The book, routes and identity sequences survive. A failed setup is a fixture failure. It cannot demonstrate a behavioral red.
5. Submit exactly one buyer command. Read `privateEventsFor(A)`, `privateEventsFor(B)`, `publicEvents()` and an independent post-command snapshot before any further mutation. Finish each borrow within the [recorder lifetime rules](event-delivery.md). Require the post-command snapshot to be engaged.

## A · Buy 2 at 100

| Observation | Required result |
| --- | --- |
| Receipt | Success. Retain the returned incoming ID as B1. |
| Buyer B | Exactly one private fill for B1, buy, instrument 1, 2 at 100, remaining 0 and filled. |
| Seller A | Exactly one private fill for the original S1, sell, instrument 1, 2 at 100, remaining 3 and still open. |
| Correlation | Same `MatchId` on both fills. Each owner sees only its own order. No extra private ACK or rejection. |
| Public stream | Exactly one anonymous trade for instrument 1, 2 at 100 with buy aggressor, and exactly one absolute sell depth update of 3 at 100 for instrument 1. No participant, order or match identifiers in either public payload. |
| Book | No bids. Exactly one ask, S1 selling 3 at 100. A newly assigned sell ID fails even if the public depth is right. |

Verify each recipient's report variant and own ID. Public privacy also depends on the [public payload types](exchange.md). Review their fields independently. A public depth update alone cannot establish identity.

## B · Buy 0 at 100

| Observation | Required result |
| --- | --- |
| Receipt | Error `RejectReason::zero_quantity`. No incoming order ID. |
| Buyer B | Exactly one private rejection for instrument 1 with the same reason. No fill or assigned order or match ID. |
| Seller A | No private event. |
| Public stream | Empty. No trade or depth update. |
| Book | The independent post-command snapshot equals the verified pre-command value, including original S1, side, price and quantity. |

The Exchange performs no matching, routing change or ID allocation on rejection. These are internal guarantees. The fixture checks the observable results without accessing private counters, exposing routes or injecting an extra command.

## Assertion boundaries

Check counts and payloads against independently specified values. Preserve ordering promised within a stream, including execution order where applicable. These cases impose no additional trade-versus-depth sequence or private-versus-public interleaving. Use the synchronous result as a receipt. Do not count it as a third stream of published events.

On failure, use the [diagnostic helper](slice-one-tooling.md) for available facts. The fixture cannot inspect the reusable execution list. Keep the assertions on typed observations even when a diagnostic field is unavailable. See the [separate test backlog](../decisions/deferred.md#test-backlog).
