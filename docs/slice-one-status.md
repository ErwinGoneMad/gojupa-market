# Slice 1 · Implementation status

**21 December 2026 · S1-02 reviewed and merged.** Start [S1-03](#s1-03-handoff) from current main. The exchange can register an instrument and rest an order. Matching and private reporting remain open.

## What exists

| Revision | What to use it for |
| --- | --- |
| [Tooling · 1f4a196](https://github.com/ErwinGoneMad/gojupa-market/tree/1f4a196957dbfe5169c255b621b809775efdd426) | Approved [decisions D001–D111](decisions/market-scope.md), C++23 tooling, scenario printer, smoke test, sanitizers, T3 actions and [Clang setup](specifications/slice-one-tooling.md#clang-and-cursor). This revision has no exchange implementation. |
| [S1-01 · 5d42567](https://github.com/ErwinGoneMad/gojupa-market/tree/5d4256786222e2c62def3df747475bbd3fce9ee9/tests) | Frozen GoogleTest fixture and two separately registered acceptance cases. This is the comparison base for S1-02. |
| [S1-02 · 71795de](https://github.com/ErwinGoneMad/gojupa-market/commit/71795de0e0dcd043465fe8c8d87993b82fd4f251) | Includes S1-01, six C++ headers, test wiring and the foundation test. Reviewed and merged together with S1-01 in [PR #6](https://github.com/ErwinGoneMad/gojupa-market/pull/6) at `2b8b166`. |

Use the [eight-file foundation diff](https://github.com/ErwinGoneMad/gojupa-market/compare/5d4256786222e2c62def3df747475bbd3fce9ee9...71795de0e0dcd043465fe8c8d87993b82fd4f251) to review S1-02 alone. The [contracts](specifications/README.md) describe the target behavior. Earlier meeting notes preserve the sequence of decisions.

## Read the code in order

1. Start at [foundation.cpp](https://github.com/ErwinGoneMad/gojupa-market/blob/71795de0e0dcd043465fe8c8d87993b82fd4f251/tests/unit/foundation.cpp). Register instrument 1 and submit a sell order for five at 100. The original snapshot stays empty and the new one contains the resting sell order S1.
2. Follow [Exchange::newOrder](https://github.com/ErwinGoneMad/gojupa-market/blob/783a21bbb38e5d05adc728e3cfdc855e133ca883/src/exchange.hpp#L55) through validation, ID assignment and book lookup. Keep [domain types](specifications/first-slice-domain.md) nearby for fixed-point prices and checked quantities.
3. [OrderBook](https://github.com/ErwinGoneMad/gojupa-market/blob/71795de0e0dcd043465fe8c8d87993b82fd4f251/src/order_book.hpp) currently rests accepted orders on their own side. The map orders prices, each deque preserves arrival order and each level tracks total quantity. The matching methods are declared only.
4. Back in Exchange, the resting order gets an owner route and the publisher emits absolute depth. The recorder keeps private and public events separate. The foundation test proves resting identity and snapshot independence. It does not independently prove every route or event invariant.

## Evidence before matching

Verified [`783a21b`](https://github.com/ErwinGoneMad/gojupa-market/commit/783a21bbb38e5d05adc728e3cfdc855e133ca883) on Linux with GCC 14.2 and CMake 4.5.1 after formatting five production headers. Both frozen files matched `5d42567` byte for byte. The [check commands](specifications/slice-one-tooling.md#reproduce-the-foundation-checks) used the local GoogleTest source override. Debug and ASan/UBSan builds gave the same results.

| Check | Observed | Required next |
| --- | --- | --- |
| Tooling and foundation | Both passed. Each acceptance fixture also registered the book and verified S1. | Keep both passing. |
| [A · buy two](https://github.com/ErwinGoneMad/gojupa-market/blob/71795de0e0dcd043465fe8c8d87993b82fd4f251/tests/acceptance/slice_one.cpp#L19) | Zero buyer events instead of one. The bid rested alongside the sell. | Fill two at 100. Both owners receive correlated fills. Publish an anonymous trade and sell depth three. Retain the original S1 with three and no bid. |
| [B · buy zero](https://github.com/ErwinGoneMad/gojupa-market/blob/71795de0e0dcd043465fe8c8d87993b82fd4f251/tests/acceptance/slice_one.cpp#L86) | Receipt correctly returned zero_quantity. Zero private buyer events instead of one. | Publish one private rejection. Preserve the book, routes and IDs. Keep seller and public streams silent. |

The first fatal assertion stops each case. Later assertions still need execution. No ASan or UBSan diagnostic appeared. The runner blocks LeakSanitizer, so the sanitizer run used `ASAN_OPTIONS=detect_leaks=0`. Repository settings are unchanged.

## Clang review

All six headers compiled independently with strict warnings. clangd resolved the foundation call to `Exchange::newOrder`. clang-format 23 passes across `src/`. The full check still flags [fixture layout](../tests/support/slice_one_fixture.hpp). Keep that file frozen.

clang-tidy 23 reported 22 optional-access warnings in tests. Seven in the foundation test and three in fixture setup follow fatal presence checks. The other twelve use the seed and snapshot established by successful setup or a snapshot checked in the case. Review found no unguarded access at these sites. Leave the checks enabled and investigate any new location.

## S1-03 handoff


| Boundary | Work for Neon | Independent review by Astra |
| --- | --- | --- |
| [PriceLevel](specifications/price-level.md) and [ladder](decisions/price-ladder.md) | Implement `matchFrontOrder`, `matchLowestOrder` and `matchHighestOrder`. | FIFO, checked aggregates, partial identity and empty-level removal. |
| [OrderBook matching diagram](specifications/order-book.md#price-time-priority) | Cross best prices at the resting price. Rest only a positive remainder. | Both sides, result reset and one execution per fill. Keep ownership outside the book. |
| [Exchange](specifications/exchange.md#private-reports) | Replace the temporary no-fill guard with D057 checked reconciliation. Route both private fills and deliver private validation failures. | Verify ID and running remainder. Resolve resting owners before removal. Rejections consume no IDs and change no state. |
| [Public feed](specifications/order-book.md#affected-levels-and-observations) | Publish an anonymous trade per execution and final absolute depth per affected key. | Check privacy, zero depth at exhausted levels and depth for any resting remainder. |

**Review gate.** Keep both acceptance cases and the fixture unchanged. Show the base-to-final diff, both passing cases, smoke, foundation, sanitizer results and any new diagnostics together. The two cases cannot prove every invariant above. Review uncovered paths explicitly and propose additional tests through the [backlog](decisions/deferred.md#test-backlog). Obtain owner approval before merging.
