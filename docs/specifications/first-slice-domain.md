# Slice 1 — domain types and order lifecycle

Design record · 2026-12-20 · [Decisions D025–D029](../decisions/market-scope.md)

The [frozen acceptance contract](first-slice-acceptance.md) governs observable behavior. This record describes the agreed type boundaries and the remaining API question. It does not authorize implementation.

## Identifiers

| Type | Representation | Responsibility |
| --- | --- | --- |
| `OrderId` | `std::uint64_t` | Exchange-assigned identity shared by matching, resting state and private routing |
| `ParticipantId` | `std::uint32_t` | Exchange routing for private outcomes |
| `InstrumentId` | `std::uint32_t` | Exchange selection of the book |

Use aliases of distinct tagged identifier types. Keep the integer private, construct explicitly and expose a named value accessor. Support equality within the same type. Exclude default construction, implicit conversions and arithmetic. Zero has no reserved meaning. Defer ordering and hashing until a use case needs them. Verify trivial copyability and representation-sized storage on supported targets.

A future `ClientOrderId` belongs to the client-facing boundary. Two participants can both submit client reference 42. The book distinguishes their orders by exchange identity. Client reference encoding, uniqueness window and mapping are deferred.

## Prices and quantities

| Type | Working representation | Meaning |
| --- | --- | --- |
| `Price` | Signed 64-bit fixed point, 1,000,000 units per point | Exact comparison and ordering across a common scale. Signed storage accommodates future negative spreads. |
| `Quantity` | Unsigned 32-bit | Submitted contracts or a computed remainder, including zero |
| `PositiveQuantity` | Unsigned 32-bit | Strictly positive quantity admitted to the book or retained at rest |
| `AggregateQuantity` | Unsigned 64-bit | Total displayed contracts at a price on one side, including zero |

The frozen fixture price **100** means **100,000,000** scaled units. Six decimal places are the working precision. A tick is a separate instrument rule. For example, a hypothetical tick of 0.0025 is 2,500 scaled units. No GOR3M tick or rounding policy is fixed here. Internal tick indices remain a storage option.

Construct quantities explicitly. Prevent unchecked overflow and underflow, including during aggregation. Subtracting a full fill can yield zero, so a remainder cannot always be a `PositiveQuantity`.

Use scoped enums for `Side` (`buy`, `sell`) and `RejectReason` (`zero_quantity`). The proposed backing type is `std::uint8_t`. Keep text and FIX codes outside matching.

## One book order

| Field | Type | Meaning |
| --- | --- | --- |
| `id` | `OrderId` | Stable across partial fills |
| `price` | `Price` | Limit price |
| `quantity` | `PositiveQuantity` | Outstanding contracts |
| `side` | `Side` | Buy or sell |

The exchange owns participant routing and chooses the instrument's book. An accepted incoming order and a resting order share this shape. No separate resting type or queue metadata is required by the contract.

```mermaid
flowchart TD
    A["Scripted submission"] --> B{"Quantity positive?"}
    B -->|No| C["One private rejection to submitter"]
    B -->|Yes| D["Exchange assigns ID and routes order"]
    D --> E["Book matches by order ID"]
    E --> F{"Remainder for each affected order"}
    F -->|Positive| G["Rest with original ID"]
    F -->|Zero| H["No resting entry"]
    G --> I["Return completed match result"]
    H --> I
```

For the frozen buy of two, both branches occur. The buyer has zero left and seller S1 retains three. The exchange reads authoritative aggregate depth before the next mutation and routes private reports separately from public events. Only a book observation proves S1 survived. For the zero buy, matching never runs.

## Open decision — scripted submission

Erwin wants one order representation through the in-process path. A valid book order already has an exchange ID and positive quantity. The scripted caller must be able to submit zero before the exchange assigns an ID. Passing the exact same fully validated object from the caller cannot express both cases.

**Proposed for review** — pass these values directly to the exchange and construct the one book order after validation.

```cpp
newOrder(ParticipantId, InstrumentId, Side, Price, Quantity)
```

This sketch leaves the return type open. It preserves one permanent order type, while the caller supplies fields. Two quantity-specialized order records would also distinguish validation stages but introduce a temporary submission type and still need an ID policy. Neither signature nor specialization is approved.

A future adapter could extract the same fields from a borrowed message view. Keep parsing and buffer lifetimes outside the book. [FIX 5.0](protocol.md) remains the future application protocol.

## Before implementation

Resolve the input shape first. Then agree book storage and invalidation guarantees, exchange and book signatures, result ownership, and how tests inspect resting identities, private reports and public events. T3 owns implementation after the contract and tests are approved.
