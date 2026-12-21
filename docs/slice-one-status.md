# Slice 1 · Implementation status

**21 December 2026 · S1-02 complete on its branch.** The exchange can register an instrument and rest an order. Matching crossing orders and private reporting remain open. The next proposed task is S1-03.

## What exists

| Revision | What to use it for |
| --- | --- |
| [main · 1f4a196](https://github.com/ErwinGoneMad/gojupa-market/tree/1f4a196957dbfe5169c255b621b809775efdd426) | Approved [decisions D001–D111](decisions/market-scope.md), C++23 tooling, scenario printer, smoke test, sanitizers, T3 actions and [Clang setup](specifications/slice-one-tooling.md#clang-and-cursor). This revision has no exchange implementation. |
| [S1-01 · 5d42567](https://github.com/ErwinGoneMad/gojupa-market/tree/5d4256786222e2c62def3df747475bbd3fce9ee9/tests) | Frozen GoogleTest fixture and two separately registered acceptance cases. This is the comparison base for S1-02. |
| [S1-02 · 71795de](https://github.com/ErwinGoneMad/gojupa-market/commit/71795de0e0dcd043465fe8c8d87993b82fd4f251) | Includes S1-01, six C++ headers, test wiring and the foundation test. The owner accepted this workflow run. The foundation has not been merged into main at this checkpoint. |

Use the [eight-file foundation diff](https://github.com/ErwinGoneMad/gojupa-market/compare/5d4256786222e2c62def3df747475bbd3fce9ee9...71795de0e0dcd043465fe8c8d87993b82fd4f251) to review S1-02 alone. Comparing against main includes S1-01. The [contracts](specifications/README.md) describe the target behavior. Earlier meeting notes preserve the sequence of decisions.

## Read the code in order

1. Start at [foundation.cpp](https://github.com/ErwinGoneMad/gojupa-market/blob/71795de0e0dcd043465fe8c8d87993b82fd4f251/tests/unit/foundation.cpp). Register instrument 1 and submit a sell order for five at 100. The original snapshot stays empty and the new one contains the resting sell order S1.
2. Follow [Exchange::newOrder](https://github.com/ErwinGoneMad/gojupa-market/blob/71795de0e0dcd043465fe8c8d87993b82fd4f251/src/exchange.hpp#L57) through validation, ID assignment and book lookup. Keep [domain types](specifications/first-slice-domain.md) nearby for fixed-point prices and checked quantities.
3. [OrderBook](https://github.com/ErwinGoneMad/gojupa-market/blob/71795de0e0dcd043465fe8c8d87993b82fd4f251/src/order_book.hpp) currently rests accepted orders on their own side. The map orders prices, each deque preserves arrival order and each level tracks total quantity. The matching methods are declared only.
4. Back in Exchange, the resting order gets an owner route and the publisher emits absolute depth. The recorder keeps private and public events separate. The foundation test proves resting identity and snapshot independence. It does not independently prove every route or event invariant.

## Evidence before matching

A Linux verification run combined the S1-02 sources with the Clang changes from [PR #4](https://github.com/ErwinGoneMad/gojupa-market/pull/4) in a temporary checkout. The fixture and acceptance source matched S1-01. Debug and ASan/UBSan builds gave the same results.

| Check | Observed | Required next |
| --- | --- | --- |
| Tooling and foundation | Both passed. Each acceptance fixture also registered the book and verified S1. | Keep both passing. |
| [A · buy two](https://github.com/ErwinGoneMad/gojupa-market/blob/71795de0e0dcd043465fe8c8d87993b82fd4f251/tests/acceptance/slice_one.cpp#L19) | Zero buyer events instead of one. The bid rested alongside the sell. | Fill two at 100. Both owners receive correlated fills. Publish an anonymous trade and sell depth three. Retain the original S1 with three and no bid. |
| [B · buy zero](https://github.com/ErwinGoneMad/gojupa-market/blob/71795de0e0dcd043465fe8c8d87993b82fd4f251/tests/acceptance/slice_one.cpp#L86) | Receipt correctly returned zero_quantity. Zero private buyer events instead of one. | Publish one private rejection. Preserve the book, routes and IDs. Keep seller and public streams silent. |

The first fatal assertion stops each case. Later assertions still need execution. No ASan or UBSan diagnostic appeared. Leak detection was disabled for this verification because the runner blocks LeakSanitizer. Repository settings are unchanged.

**Tooling follow-up.** clangd resolved the foundation call to Exchange::newOrder. clang-tidy 23 reported 22 optional-access warnings in tests, including accesses after GoogleTest setup and assertions. Check the guards before classifying them. clang-format 23 flagged five headers and the frozen fixture. Review style changes separately and preserve frozen assertions.

## Next steps

- Review S1-02 against S1-01. Keep the two failing assertions as the starting evidence. Start S1-03 from the foundation with current tooling and get owner approval for scope.
- Implement [price-time matching](specifications/order-book.md#price-time-priority). Consume the best crossing levels FIFO, preserve partially filled order identity and rest only a positive remainder.
- Update [Exchange](specifications/exchange.md) in the same task. The current no-fill guard stops on any execution. Replace that temporary assumption with the D057 checked reconciliation before exercising matching end to end. Preserve ownership until each resting fill has been routed. Complete both private paths and public trade and depth publication.
- Rerun the [unchanged cases and checks](specifications/slice-one-tooling.md#reproduce-the-foundation-checks). Review the full diff and obtain human merge approval. [Benchmarking](architecture/operation-costs.md#benchmark-design) follows correctness.

