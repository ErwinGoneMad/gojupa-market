# Slice 1 · Exchange submission and routing

Accepted 2026-12-21 · [D046–D065 and D092–D097](../decisions/market-scope.md) · [Domain types](first-slice-domain.md) · [OrderBook](order-book.md) · [Frozen acceptance scenarios](first-slice-acceptance.md)

The scripted caller supplies a participant and a request. The exchange validates the request, assigns an ID, selects the book, tracks resting ownership and separates private reports from anonymous public events. The book owns matching and resting state. The fixture still uses one instrument.

## Submission contract

```cpp
struct NewOrderRequest {
    InstrumentId instrument_id;
    Side side;
    Price price;
    Quantity quantity;
};

enum class RejectReason : std::uint8_t {
    zero_quantity,
    unknown_instrument
};

using OrderIdGenerator = SequentialIdGenerator<OrderId>;
using MatchIdGenerator = SequentialIdGenerator<MatchId>;
using SubmissionResult = std::expected<OrderId, RejectReason>;
using BookRegistry = std::unordered_map<InstrumentId, OrderBook>;
using OrderRoutingTable = std::unordered_map<OrderId, ParticipantId>;

class Exchange {
public:
    explicit Exchange(EventPublisher& publisher);

    [[nodiscard]] std::expected<void, RegistrationError>
    registerInstrument(InstrumentId instrument_id);

    [[nodiscard]] std::optional<BookSnapshot>
    snapshot(InstrumentId instrument_id) const;

    [[nodiscard]] SubmissionResult newOrder(
        ParticipantId participant_id,
        const NewOrderRequest& request
    );

private:
    struct ValidatedOrderRequest {
        PositiveQuantity quantity;
        std::reference_wrapper<OrderBook> book;
    };

    [[nodiscard]] std::expected<ValidatedOrderRequest, RejectReason>
    validateOrder(const NewOrderRequest& request);

    EventPublisher& publisher_;
    BookRegistry books_;
    OrderIdGenerator order_id_generator_;
    MatchIdGenerator match_id_generator_;
    OrderRoutingTable order_owners_;
    std::optional<MatchResult> match_result_;
};
```

The excerpt refers to the startup error type described below. See [event delivery](event-delivery.md) for the publisher alias, recorder and submission guard. The tagged keys require hash support consistent with equality. The caller supplies participant identity separately from the trade instructions. Authentication is outside the scripted fixture.

The return value is the synchronous receipt. Success carries the exchange ID even for an immediately filled order. Failure carries the same reason as the single private rejection. The receipt generates no extra ACK. Private fills and public market events use separate outputs.

## Startup and observation

Register instruments explicitly during startup, before the first submission. The registry owns one initially empty book per distinct instrument ID. Only the ID is needed. A duplicate returns a distinct `RegistrationError` denoting duplicate registration and leaves the original book intact. This is a startup error, separate from an order rejection. Dynamic listing and product metadata remain deferred.

| `snapshot(instrument_id)` | Meaning |
| --- | --- |
| `std::nullopt` | Instrument absent. Observation never creates a book. |
| Engaged snapshot with two empty sides | Registered instrument with no resting orders. |
| Engaged snapshot with orders | Independent copies in [book priority order](order-book.md#affected-levels-and-observations). |

Observe completed commands from the owning thread. The fixture obtains snapshots through this API and has no access to book internals, routing tables or ID generators. An owning snapshot remains valid across further commands.

## Validation precedence

| First applicable condition | Outcome |
| --- | --- |
| Quantity is zero, including on an unknown instrument | Return `zero_quantity` without looking up a book. |
| Quantity is positive and the instrument is absent | Return `unknown_instrument` without creating a book. |
| Quantity is positive and the instrument exists | Produce a checked `PositiveQuantity` and borrow the resolved book for this call. |

Use one `books_.find(request.instrument_id)` lookup for a positive submission. Use its result directly. Indexing with `operator[]` could create an unintended book. Never retain the reference beyond the synchronous call.

Both rejection paths issue exactly one private rejection to the submitter. They consume no ID, invoke no book, change no routes, emit no fills or public events and never replay the previous result. The additional reason is part of the API. The frozen acceptance suite still has two scenarios.

```mermaid
flowchart TD
    A["Participant and request"] --> B{"Quantity positive?"}
    B -->|No| C["zero_quantity"]
    B -->|Yes| D{"Book found?"}
    D -->|No| E["unknown_instrument"]
    C --> F["Return error and reject privately once"]
    E --> F
    D -->|Yes| G["Assign ID and build Order"]
    G --> H["Apply order to resolved book"]
    H --> I["Resolve fills and update routes"]
    I --> J["Finish outputs and return ID"]
```

## Identity and ownership

The exchange owns two independent instances of a non-copyable `SequentialIdGenerator<Id>`. Constrain the template to compatible 64-bit identifier types. Each instance has its own plain `std::uint64_t` counter starting at zero. Its `next()` operation produces the corresponding tagged value. The single processing thread owns both sequences across all books. Never recycle IDs. Stop before wraparound.

- Allocate one `OrderId` per accepted order, including orders that immediately fill.
- Allocate one `MatchId` per execution while traversing the completed result in order. Use it for both private fills. An order that rests without trading consumes no match ID. Rejections consume neither ID.

The registry owns each book by value. For each accepted submission, construct the validated `Order` and use the [C1 result lifecycle](order-book.md). Finish processing this command before accepting another. Treat missing resting ownership as an internal invariant failure under the agreed fail-stop policy.

**Routing invariant.** At every successful command boundary the route keys equal the set of resting order IDs across all books. Each key resolves to its submitting participant. The temporary changes during matching are private to the exchange.

| Order during this command | Source of participant identity | Route action |
| --- | --- | --- |
| Incoming, completely filled | Submission argument | Never insert. |
| Incoming, partly or entirely resting | Submission argument | Insert once for its positive remainder. |
| Resting, partially filled | Existing route | Retain the route and original ID. |
| Resting, fully filled | Existing route | Resolve the participant and construct its private report before erasing the route. |
| Resting, untouched | Existing route | Leave unchanged. |

For every execution, resolve the incoming ID from the completed result and the resting ID from the level match. Use the submitted participant directly for the incoming side. Consume the execution list and read [final depth](order-book.md) before result reuse or another command. The exchange must keep route changes consistent with matching before the next submission. This defines no ordering guarantee between output streams.

## Private reports

```cpp
struct FillReport {
    OrderId order_id;
    MatchId match_id;
    Price execution_price;
    InstrumentId instrument_id;
    PositiveQuantity executed_quantity;
    Quantity remaining_quantity;
    Side side;

    [[nodiscard]] bool isFilled() const noexcept;
};

struct RejectionReport {
    InstrumentId instrument_id;
    RejectReason reason;
};
```

For each match, construct two private fills. Both carry the same match ID, instrument, execution price and executed quantity. Each carries only its own order ID, side and remaining quantity immediately after that execution. Route the report to the owner without revealing the counterparty. Keep the match ID out of the public feed and the book. The exchange assigns it after matching, so the existing `MatchResult` stays unchanged.

`isFilled()` returns true exactly when the reported remainder is zero. Derive it without a stored status field. A rejection contains the requested instrument and the validation reason. It has no assigned order or match ID.

| Frozen buy of 2 against S1 selling 5 | Order ID | Match ID | Side | Fill | Remaining | isFilled() |
| --- | --- | --- | --- | --- | --- | --- |
| Buyer's report | B1 | M1 | Buy | 2 at 100 | 0 | True |
| Seller's report | S1 | M1 | Sell | 2 at 100 | 3 | False |

B1, S1 and M1 are illustrative labels. The frozen assertions remain unchanged. For the incoming side, start with the submitted quantity. In execution order, check each fill against the running remainder, subtract it and use the new remainder for that fill. For a buy of 20 filled in lots of 5, 8 and 7, report 15, 7 and 0 respectively. For the resting side, use the remainder in that execution's `MatchExecution`. Verify the incoming result agrees with `MatchResult::incoming_remaining_quantity` after the last fill, including the no-fill case. Underflow or disagreement is an internal invariant failure.

## Public events and delivery boundary

```cpp
struct Trade {
    InstrumentId instrument_id;
    Price price;
    PositiveQuantity quantity;
    Side aggressor_side;
};

struct DepthUpdate {
    InstrumentId instrument_id;
    Price price;
    AggregateQuantity quantity;
    Side side;
};

using PrivateEvent = std::variant<FillReport, RejectionReport>;
using PublicEvent = std::variant<Trade, DepthUpdate>;
```

Generate one anonymous trade per execution at the resting price. The aggressor is the incoming side. Publish one final absolute depth per affected instrument, side and price using the [book's affected-level rules](order-book.md). Zero means that level is gone. A resting remainder can change depth without a trade. No public payload carries a participant, order or match ID.

Use two distinct event families and an injected sink checked by a C++ concept. Private delivery carries a recipient alongside the private payload. Public delivery accepts only public payloads. Keep delivery outside the book. The two families do not imply a cross-stream ordering guarantee.

The [publisher and recorder contract](event-delivery.md) defines synchronous borrowing, independent recording, reset, delivery failures and reentrancy. Slice 1 uses one recorder.

## Walkthrough against the frozen fixture

Start each case with S1 selling 5 at 100 and a route from S1 to seller A. Begin capturing outputs after seeding.

| Submission by B | Receipt and reports | Book and routing after the command |
| --- | --- | --- |
| Buy 2 at 100 | B gets the incoming ID. A and B each receive their own fill for 2 at 100. Public outputs show one anonymous trade and sell depth 3. | S1 remains with 3. Only S1 → A remains in the routing table. |
| Buy 0 at 100 | Error `zero_quantity`. Only B receives a private rejection. No public output. | S1 remains with 5. The route and next ID are unchanged. |

See the [approved fixture and assertions](slice-one-fixture.md) for the complete checks. Later validation rules remain in [deferred work](../decisions/deferred.md).
