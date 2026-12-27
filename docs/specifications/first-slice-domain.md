# Slice 1 — domain types and order lifecycle

Updated 2026-12-21 · [D025–D029 and D085–D091](../decisions/market-scope.md)

The [frozen acceptance contract](first-slice-acceptance.md) governs observable behavior. This record describes the agreed type boundaries and the accepted submission boundary. It does not authorize implementation.

## Identifiers

| Type | Representation | Responsibility |
| --- | --- | --- |
| `OrderId` | `std::uint64_t` | Exchange-assigned identity shared by matching, resting state and private routing |
| `MatchId` | `std::uint64_t` | One match shared by both [private fill reports](exchange.md), assigned by the exchange |
| `ParticipantId` | `std::uint32_t` | Exchange routing for private outcomes |
| `InstrumentId` | `std::uint32_t` | Exchange selection of the book |

Use aliases of distinct tagged identifier types. Keep the integer private, construct explicitly and expose a named value accessor. Support equality within the same type. Exclude default construction, implicit conversions and arithmetic. Zero has no reserved meaning. Support hashing for `OrderId` and `InstrumentId` in the routing table and book registry. Defer identifier ordering and other hashing until needed. Verify trivial copyability and representation-sized storage on supported targets.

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

Use scoped enums for `Side` (`buy`, `sell`) and `RejectReason` (`zero_quantity`, `unknown_instrument`). Use `std::uint8_t` for `RejectReason`. The same backing type is proposed for `Side`. Keep text and wire encodings outside matching.

## Checked arithmetic

Session 12 · Use explicit construction and conversions. There is no implicit conversion between quantity types. Use `constexpr` where practical for construction, comparisons and valid arithmetic. A compile-time expression must obey the same limits as its runtime counterpart.

| Operation | Domain result |
| --- | --- |
| `PositiveQuantity::from(Quantity)` | `std::optional<PositiveQuantity>`. Zero yields an empty optional. Every nonzero input succeeds. |
| Explicit positive to ordinary quantity | `Quantity` with the same value |
| `Quantity - PositiveQuantity` | `Quantity`, including zero |
| `PositiveQuantity - PositiveQuantity` | `Quantity`, including zero |
| `AggregateQuantity + PositiveQuantity` | `AggregateQuantity` |
| `AggregateQuantity - PositiveQuantity` | `AggregateQuantity`, including zero |
| Minimum of two positive quantities | `PositiveQuantity` |

Offer compound assignment where the result stays in the left operand's domain. In particular, a positive value cannot represent the zero result of a full fill. Compute that remainder in `Quantity`. Convert back only if a positive remainder must rest. Multiplication, division and unrelated cross-unit operators are outside this slice.

The Exchange maps zero input to `RejectReason::zero_quantity`. When an internal invariant requires a positive quantity, a failed conversion stops the simulation. Check bounds **before** arithmetic. Underflow or overflow is an internal [fail-stop condition](order-book.md#failure-boundary) in release builds too. Exact subtraction to zero is valid.

### Price construction

| Expression | Scaled integer | Points |
| --- | ---: | ---: |
| `Price::fromWhole(100)` | 100,000,000 | 100 |
| `Price::fromRaw(100'000'000)` | 100,000,000 | 100 |
| `Price::fromRaw(100'250'000)` | 100,250,000 | 100.25 |

`fromRaw` takes signed scaled units. `fromWhole` checks both signed bounds before multiplying whole points by 1,000,000. Apply the same internal overflow policy. Exclude floating-point construction. Text parsing, decimal literals and tick validation remain deferred.

### Comparisons

Within each type, give `Price`, `Quantity`, `PositiveQuantity` and `AggregateQuantity` equality and ordering. Give IDs, `Order` and `BookSnapshot` value equality only. Default comparisons where they express those semantics. In particular, order equality includes identity, side, price and outstanding quantity.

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
    B -->|Yes| K{"Instrument registered?"}
    K -->|No| C
    K -->|Yes| D["Assign ID and submit to resolved book"]
    D --> E["Book matches by order ID"]
    E --> F{"Remainder for each affected order"}
    F -->|Positive| G["Rest with original ID"]
    F -->|Zero| H["No resting entry"]
    G --> I["Complete caller-owned match result"]
    H --> I
```

For the frozen buy of two, both branches occur. The buyer has zero left and seller S1 retains three. The exchange reads authoritative aggregate depth before the next mutation and routes private reports separately from public events. Only a book observation proves S1 survived. For the zero buy, matching never runs.

## Scripted submission

The [Exchange contract](exchange.md) accepts a participant and a `NewOrderRequest` with instrument, side, price and zero-capable quantity. After validation the exchange assigns the ID and constructs the one accepted order type. A future [protocol adapter](protocol.md) can supply these fields without coupling matching to message storage.

The [OrderBook contract](order-book.md) covers result reuse and snapshot observation. The [acceptance fixture](slice-one-fixture.md) uses these types throughout.
