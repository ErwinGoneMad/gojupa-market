# Slice 1 · Closed

**22 December 2026 · Correctness baseline [4877175](https://github.com/ErwinGoneMad/gojupa-market/tree/4877175af5ba3b053b3c92987b62d76e62effa6f).** A scripted caller submits limit orders to an in-process C++23 exchange. The recorder owns private fills and rejections, anonymous trades and final depth updates. The two [frozen scenarios](specifications/first-slice-acceptance.md) and three component scenarios pass. [B1](specifications/benchmark-baseline.md) will measure this implementation. Networking and cancellation remain [deferred](decisions/deferred.md).


## What exists

| Revision | What to use it for |
| --- | --- |
| [Tooling · 1f4a196](https://github.com/ErwinGoneMad/gojupa-market/tree/1f4a196957dbfe5169c255b621b809775efdd426) | Approved [decisions D001–D111](decisions/market-scope.md), C++23 tooling, scenario printer, smoke test, sanitizers, T3 actions and [Clang setup](specifications/slice-one-tooling.md#clang-and-cursor). This revision has no exchange implementation. |
| [S1-01 · 5d42567](https://github.com/ErwinGoneMad/gojupa-market/tree/5d4256786222e2c62def3df747475bbd3fce9ee9/tests) | Frozen GoogleTest fixture and two separately registered acceptance cases. Use this revision for every frozen-file comparison. |
| [S1-02 · 71795de](https://github.com/ErwinGoneMad/gojupa-market/commit/71795de0e0dcd043465fe8c8d87993b82fd4f251) | Includes S1-01, six C++ headers, test wiring and the foundation test. Reviewed and merged together with S1-01 in [PR #6](https://github.com/ErwinGoneMad/gojupa-market/pull/6) at `2b8b166`. |
| [Pre-match · df825ac](https://github.com/ErwinGoneMad/gojupa-market/tree/df825acbb01af12a17d12a14382d00a919c7d4b6) | [PR #7](https://github.com/ErwinGoneMad/gojupa-market/pull/7) recorded the foundation and Clang baseline. Both compiled cases still failed here. |
| [S1-03 · bafeb7f](https://github.com/ErwinGoneMad/gojupa-market/compare/df825acbb01af12a17d12a14382d00a919c7d4b6...bafeb7f5fbe40bb1a6ef12ab4d3e50c756c36f82) | Four production headers changed. Merge [c5318c3](https://github.com/ErwinGoneMad/gojupa-market/commit/c5318c3de067c84f0606e6107ff8275923aa0026) has the same tree. |
| [S1-04 · 4877175](../tests/unit/exchange_component.cpp) | Three component tests cover sweeps with residual routing, partial-fill FIFO priority and interleaved rejections. This commit went directly to main. The technical review followed the push. |

## Read the code in order

1. Open [the fixture](../tests/support/slice_one_fixture.hpp) and [both cases](../tests/acceptance/slice_one.cpp). Each case starts with a fresh exchange. Clearing the recorder keeps the original sell order S1 and its owner route.
2. [Exchange::newOrder](https://github.com/ErwinGoneMad/gojupa-market/blob/bafeb7f5fbe40bb1a6ef12ab4d3e50c756c36f82/src/exchange.hpp#L55) guards the entire submission. A zero quantity or unknown instrument produces a private rejection before the exchange consumes any ID. An accepted order gets one ID, even if it fills immediately.
3. [OrderBook::newOrder](https://github.com/ErwinGoneMad/gojupa-market/blob/bafeb7f5fbe40bb1a6ef12ab4d3e50c756c36f82/src/order_book.hpp#L28) clears the reusable result and selects a side. [matchOrder](https://github.com/ErwinGoneMad/gojupa-market/blob/bafeb7f5fbe40bb1a6ef12ab4d3e50c756c36f82/src/order_book.hpp#L94) repeatedly asks for the best opposing price. Only a positive remainder rests at the original limit.
4. [MapPriceLadder::matchAt](https://github.com/ErwinGoneMad/gojupa-market/blob/bafeb7f5fbe40bb1a6ef12ab4d3e50c756c36f82/src/price_ladder.hpp#L101) saves the resting price before [PriceLevel::matchFrontOrder](https://github.com/ErwinGoneMad/gojupa-market/blob/bafeb7f5fbe40bb1a6ef12ab4d3e50c756c36f82/src/price_level.hpp#L31) consumes the FIFO front. A partial fill preserves priority and ID. An empty level disappears by iterator.
5. [Exchange::validateMatchResult](https://github.com/ErwinGoneMad/gojupa-market/blob/bafeb7f5fbe40bb1a6ef12ab4d3e50c756c36f82/src/exchange.hpp#L198) checks identity, prices, ownership and the running remainder before publication. [Delivery](https://github.com/ErwinGoneMad/gojupa-market/blob/bafeb7f5fbe40bb1a6ef12ab4d3e50c756c36f82/src/exchange.hpp#L101) produces two private fills and one anonymous trade per execution. [Final depth](https://github.com/ErwinGoneMad/gojupa-market/blob/bafeb7f5fbe40bb1a6ef12ab4d3e50c756c36f82/src/exchange.hpp#L232) uses the completed book, once per affected key.

## Evidence before matching

The same [check sequence](specifications/slice-one-tooling.md#reproduce-the-foundation-checks) exercised both revisions. Both files matched S1-01 byte for byte. The first failing assertion at the baseline prevented later assertions from running until S1-03.

| Check | Before · df825ac | After · bafeb7f |
| --- | --- | --- |
| Tooling and foundation | Passed | Passed |
| [A · buy two](https://github.com/ErwinGoneMad/gojupa-market/blob/bafeb7f5fbe40bb1a6ef12ab4d3e50c756c36f82/tests/acceptance/slice_one.cpp#L19) | Zero buyer events. The bid rested alongside S1. | Buyer and seller share one match ID. Trade 2 at 100, ask depth 3. Only S1 remains, with 3. |
| [B · buy zero](https://github.com/ErwinGoneMad/gojupa-market/blob/bafeb7f5fbe40bb1a6ef12ab4d3e50c756c36f82/tests/acceptance/slice_one.cpp#L86) | Receipt returned `zero_quantity`, but no private event arrived. | Exactly one buyer rejection with the receipt reason. No seller or public event. Snapshot unchanged. |

## Clang review

All six production headers compiled independently with strict warnings. clang-format 23 passed across `src/`. The full check still reports formatting in the [frozen fixture](../tests/support/slice_one_fixture.hpp). The 22 clang-tidy optional-access warnings all match the baseline, including location. Twelve are in acceptance, seven in foundation and three in the fixture. The test setup and fatal presence checks guard these accesses. Keep the diagnostics enabled.

## Closeout evidence

The acceptance source and fixture match the Git blobs at S1-01. Both compiled cases reproduced their intended failures with the six headers from `df825ac`. At `4877175` the same cases passed unchanged. The production headers, tests and build inputs checked locally matched this revision.

| Linux · GCC 14.2 · pinned offline GoogleTest | Result |
| --- | --- |
| `ctest --test-dir build/dev --no-tests=error --output-on-failure` | 7/7 including 1 tooling, 1 foundation, 2 acceptance and 3 component |
| `ASAN_OPTIONS=detect_leaks=0 ctest --preset sanitize` | 7/7 with ASan and UBSan. Leak detection disabled under tracing. |
| `bash tools/clang format-check` | 12 diagnostics confined to the frozen fixture. Keep it unchanged. |
| `bash tools/clang tidy` | 22 existing test warnings as above. None in the new component tests. |

A temporary boundary probe also exercised independent books, global ID progression, negative raw prices, aggregate depth above 32 bits, owning snapshots and both sides of a self-match. These are exploratory observations. The committed suite has seven cases. ID exhaustion and arithmetic fail-stop paths received static review only. See [remaining tests](decisions/deferred.md#test-backlog).

The owner approved closeout after review. Future work goes through a branch and human-reviewed PR. No latency or throughput claim accompanies this milestone.
