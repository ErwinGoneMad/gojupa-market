# Slice 1 — price ladders and FIFO depth

Updated 2026-12-21 · [Operation costs](../architecture/operation-costs.md) · [Decision register](market-scope.md) · [Domain types](../specifications/first-slice-domain.md)

## D030–D031 · One ladder type, two instances

The book selects the highest bid and lowest ask. Both ladders store prices in ascending order. The book selects the side and price key when placing a resting order.

```mermaid
flowchart TD
    Book["OrderBook"] --> B["Bids · maximum key wins"]
    Book --> A["Asks · minimum key wins"]
    B --> BK["Key 99.75"]
    A --> AK["Key 100.00"]
    A --> AK2["Key 100.25"]
    BK --> BL["PriceLevel · depth 6"]
    AK --> AL["PriceLevel · depth 9"]
    AK2 --> AL2["PriceLevel · depth 8"]
    AL --> Q["FIFO · front to back"]
    Q --> S1["S1 · sell 5 at 100.00"]
    S1 --> S2["S2 · sell 4 at 100.00"]
```

The diagram expands only the best ask. The FIFO arrows show time priority. They imply no particular memory layout.

Use a `PriceLadder` alias selecting a concrete wrapper around `std::map<Price, PriceLevel>`. Check the wrapper against a C++ concept. The wrapper owns storage and the concept checks the interface. Ordering, lifetime and complexity guarantees still need behavioral verification.

| Operation | Initial map cost for P active levels on one side |
| --- | --- |
| Read lowest or highest occupied key | O(1) |
| Find or insert a level by price | O(log P) |
| Match one FIFO front and remove its level if exhausted | O(1) amortized |
| Read depth once the level is located | O(1) |

A plain alias to the map would expose its iterator and invalidation rules to matching. Keep those details inside the wrapper. Callers cannot assume references survive structural changes. Compare flat and dense alternatives later using the same workload and behavior checks.

## D032–D033 · What a level owns

A `PriceLevel` owns the FIFO of resting orders and one running `AggregateQuantity`. It stores no price field. The key identifies the price and each `Order` retains its limit price. The book must place every order under its own price and on its own side. A level can maintain FIFO and depth without reading the price.

**Invariant** — after each completed update, the level total equals the sum of all outstanding quantities in its FIFO. Each resting quantity is positive. Only occupied levels participate in best-price selection.

```mermaid
flowchart TD
    Before["Ask 100.00 · depth 9"] --> Old["Front S1 × 5, then S2 × 4"]
    Old --> Fill["Buy 2 at 100.00 fills against S1"]
    Fill --> Front["S1 stays first with 3 remaining"]
    Fill --> Total["Decrease depth by 2"]
    Front --> After["Ask 100.00 · S1 × 3, S2 × 4 · depth 7"]
    Total --> After
```

This example adds a second order to expose a common error. Publishing S1's remaining **3** would understate the actual depth of **7**. The [frozen fixture](../specifications/first-slice-acceptance.md) contains only S1, so its correct depth is **3**. The example adds no acceptance requirement.

| Event | FIFO effect | Aggregate effect |
| --- | --- | --- |
| Rest a quantity | Append at the back | Add the resting quantity |
| Partial fill | Reduce the front in place, preserving identity and priority | Subtract the fill once |
| Full fill | Remove the exhausted front | Subtract the fill once, with no second deduction on removal |
| Zero-quantity rejection | Exchange rejects before book access | Unchanged |

Incremental accounting avoids scanning the queue on every depth read. It introduces a consistency obligation on every mutation. Guard against overflow and underflow. The exchange reads post-match depth from the book before another submission can change it.

## D066–D069 · Best price and one FIFO match

Agreed 2026-12-21. The following excerpt covers price observation and matching. Both sides use the same ladder type.

```cpp
[[nodiscard]] std::optional<Price> lowestPrice() const noexcept;
[[nodiscard]] std::optional<Price> highestPrice() const noexcept;

[[nodiscard]] Execution matchLowestOrder(PositiveQuantity requested);
[[nodiscard]] Execution matchHighestOrder(PositiveQuantity requested);
```

| Incoming side | Opposite ladder | Observe | Cross when | Match one front |
| --- | --- | --- | --- | --- |
| Buy | Asks | `lowestPrice()` | Limit ≥ ask | `matchLowestOrder` |
| Sell | Bids | `highestPrice()` | Limit ≤ bid | `matchHighestOrder` |

An empty ladder returns `std::nullopt` from either price query. The book stops matching if no price exists or the price does not cross. It decides whether to rest a positive remainder. The ladder owns insertion of levels and exposes no mutable level references.

For each crossing price the book supplies a strictly positive request. The ladder copies the selected key, calls `PriceLevel::matchFrontOrder` once and removes the level if its FIFO became empty. It returns an owning `Execution` containing the copied price and the level's result. The book appends this execution and checks the next price if quantity remains. No iterator or reference into an erased level is used.

Calling either match operation on an empty ladder violates an internal precondition. Apply the [fail-stop policy](../specifications/order-book.md#failure-boundary) even in release builds. The single writer permits no intervening mutation between the book's crossing check and the match.

## D070–D073 · Insertion and ordered observation

Agreed 2026-12-21. These declarations describe the interface. T3 chooses the insertion mechanics and range composition within the agreed storage baseline.

```cpp
template<typename R>
concept ReadOnlyOrderRange =
    std::ranges::input_range<R> &&
    std::same_as<std::ranges::range_reference_t<R>, const Order&>;
```

The ladder exposes these operations in addition to the price queries and matches above.

```cpp
void addRestingOrder(Order order);

[[nodiscard]] ReadOnlyOrderRange auto ordersAscending() const;
[[nodiscard]] ReadOnlyOrderRange auto ordersDescending() const;
```

The book passes a positive resting order to the ladder for its side. The ladder selects the level using `order.price`, creates it if absent and appends the order at the FIFO tail. No separate price argument or mutable storage handle crosses this boundary.

### Traversal and lifetimes

The [level](../specifications/price-level.md) exposes its resting orders in FIFO order. Each ladder traversal lazily yields every resting order once. An empty ladder yields an empty range. Changing direction reverses only price priority.

| Resting orders in arrival order at each price | Ascending traversal | Descending traversal |
| --- | --- | --- |
| 101 holds A then B. 102 holds C then D. | A, B, C, D | C, D, A, B |

- Keep the owner alive and unchanged throughout traversal. Keep the range alive while using its iterators. Finish observing before any mutation. Discard the range, iterators and references before the owner changes or is destroyed.
- A consumer can rely on one pass. The concept checks input traversal and the reference type. It cannot verify correct ordering, laziness, referent lifetime or the absence of other mutable access paths. `std::ranges::borrowed_range` is unnecessary because iterators need not outlive the range object.
- [Book snapshots](../specifications/order-book.md) own copies of the descending bids and ascending asks. Only those copies survive subsequent book mutations. Matching continues to use the extremity operations.

## D074–D076 · Compile-time contract

Agreed 2026-12-21. A default-constructed ladder is empty. The book uses the same concrete type for both sides.

```cpp
template<typename T>
concept PriceLadderLike =
    std::default_initializable<T> &&
    requires(
        T& ladder,
        const T& observed,
        Order order,
        Price price,
        PositiveQuantity quantity
    ) {
        { observed.lowestPrice() } noexcept
            -> std::same_as<std::optional<Price>>;
        { observed.highestPrice() } noexcept
            -> std::same_as<std::optional<Price>>;
        { observed.depthAt(price) }
            -> std::same_as<AggregateQuantity>;

        { ladder.addRestingOrder(order) }
            -> std::same_as<void>;
        { ladder.matchLowestOrder(quantity) }
            -> std::same_as<Execution>;
        { ladder.matchHighestOrder(quantity) }
            -> std::same_as<Execution>;

        { observed.ordersAscending() }
            -> ReadOnlyOrderRange;
        { observed.ordersDescending() }
            -> ReadOnlyOrderRange;
    };

using PriceLadder = MapPriceLadder;
static_assert(PriceLadderLike<PriceLadder>);
```

The check applies to the selected alias once the concrete type is complete. Only the two price queries require nonthrowing calls. A missing price has zero depth. Reading depth leaves the ladder unchanged.

The concept checks valid calls and their result types. It cannot distinguish an insertion taking `Order` by value from a compatible overload taking `const Order&`. Review the by-value signature separately against D070. Default construction also needs a behavioral check for emptiness. Priority, quantities, traversal lifetimes and operation costs require separate verification.

Keep `OrderBook` concrete in Slice 1. The [benchmark follow-up](deferred.md) records when to introduce a constrained book template and a shared behavioral suite.

## Ladder invariants

D077 · Approved 2026-12-21. Apply these guarantees to every ladder at successful operation boundaries. They complement [I01–I15](../specifications/order-book.md#invariants). Check them through review and tests without adding whole-book scans to matching.

| ID | Required behavior |
| --- | --- |
| L01 | A newly default-constructed ladder is empty. |
| L02 | Each occupied price maps to exactly one level on this ladder. |
| L03 | No empty level remains after a successful mutation. |
| L04 | Every resting order's limit price equals its level's key. |
| L05 | Price observations yield the actual minimum and maximum occupied keys. Both are absent on an empty ladder. |
| L06 | An unoccupied price has zero depth. |
| L07 | A read never creates a level or changes price, quantity, identity or priority. |
| L08 | One match consumes a positive quantity from exactly one FIFO front. A partial fill preserves its ID and position. Only a full fill removes it. |
| L09 | The execution carries the original resting price, including when its level disappears. |
| L10 | A complete traversal yields every resting order exactly once in the requested price direction and always in FIFO order within a price. |
| L11 | No mutable reference, iterator or handle into ladder storage escapes. |
| L12 | Check all depth arithmetic before an addition or subtraction could wrap. |

## Baseline cost targets

D078–D079 · For one side let P count occupied prices and N count resting orders. Logarithmic bounds include a constant for empty and singleton ladders.

| Operation | Map and deque target |
| --- | --- |
| Lowest or highest price | O(1) |
| Depth by price or insertion | O(log P) |
| Match at either extremity, including possible level removal | O(1) amortized |
| Full traversal in either direction | O(N) |
| Storage | O(P + N) |

The map distinguishes removing an already located element from searching for a key to remove. A second key search at every level exhaustion adds logarithmic work. The interface leaves mechanics to T3. The [full operation chart](../architecture/operation-costs.md) shows where this distinction affects a sweep.

Keep L01–L12 fixed when comparing alternatives. Document each candidate's time, space and allocation costs separately. A different asymptotic cost can be a worthwhile trade under a measured workload.

## Allocation boundary

D080 · The rule covers successful operations inside the ladder, including its FIFO. It applies to both sides.

| Path | Policy |
| --- | --- |
| Lowest price, highest price, depth by price | No new dynamic allocation, including empty and absent cases. |
| Match an existing FIFO front | No new dynamic allocation, even on a full fill that empties a level. Deallocation is permitted. |
| Rest an order | May allocate for an existing FIFO or a new price. |
| Materialize a book snapshot | May allocate for independent order copies. |
| Append an execution to the book result | Growth is allowed under [C1](../specifications/order-book.md#one-call-one-result). This occurs outside the ladder. |
| Route or record events | Hash table and vector growth remain possible outside the ladder. |

Treat this as a contract to verify on each supported toolchain. A complexity bound alone does not establish allocation behavior. Track frees independently. [Strict engine-wide guarantees](deferred.md#allocation-and-latency) remain deferred. The existing [fail-stop boundary](../specifications/order-book.md#failure-boundary) applies on internal failure.
