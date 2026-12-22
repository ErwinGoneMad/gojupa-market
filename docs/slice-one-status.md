# Slice 1 · Implementation status

> Temporary internal handoff. Retire this checkpoint once the team has moved on from Slice 1.

**22 December 2026 · S1-03 merged in [PR #8](https://github.com/ErwinGoneMad/gojupa-market/pull/8).** The in-process C++23 exchange passes both [frozen scenarios](specifications/first-slice-acceptance.md). A scripted caller submits a limit order through the public API. The recorder owns the resulting events. Network clients, cancellation and benchmarking remain [deferred](decisions/deferred.md).


## What exists

| Revision | What to use it for |
| --- | --- |
| [Tooling · 1f4a196](https://github.com/ErwinGoneMad/gojupa-market/tree/1f4a196957dbfe5169c255b621b809775efdd426) | Approved [decisions D001–D111](decisions/market-scope.md), C++23 tooling, scenario printer, smoke test, sanitizers, T3 actions and [Clang setup](specifications/slice-one-tooling.md#clang-and-cursor). This revision has no exchange implementation. |
| [S1-01 · 5d42567](https://github.com/ErwinGoneMad/gojupa-market/tree/5d4256786222e2c62def3df747475bbd3fce9ee9/tests) | Frozen GoogleTest fixture and two separately registered acceptance cases. Use this revision for every frozen-file comparison. |
| [S1-02 · 71795de](https://github.com/ErwinGoneMad/gojupa-market/commit/71795de0e0dcd043465fe8c8d87993b82fd4f251) | Includes S1-01, six C++ headers, test wiring and the foundation test. Reviewed and merged together with S1-01 in [PR #6](https://github.com/ErwinGoneMad/gojupa-market/pull/6) at `2b8b166`. |
| [Pre-match · df825ac](https://github.com/ErwinGoneMad/gojupa-market/tree/df825acbb01af12a17d12a14382d00a919c7d4b6) | [PR #7](https://github.com/ErwinGoneMad/gojupa-market/pull/7) recorded the foundation and Clang baseline. Both compiled cases still failed here. |
| [S1-03 · bafeb7f](https://github.com/ErwinGoneMad/gojupa-market/compare/df825acbb01af12a17d12a14382d00a919c7d4b6...bafeb7f5fbe40bb1a6ef12ab4d3e50c756c36f82) | Four production headers changed. Merge [c5318c3](https://github.com/ErwinGoneMad/gojupa-market/commit/c5318c3de067c84f0606e6107ff8275923aa0026) has the same tree. |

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

## S1-03 handoff

