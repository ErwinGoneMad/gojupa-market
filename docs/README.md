# Gojupa engineering guide

[Project overview](../README.md) · [Run the acceptance tests](../README.md#try-it)

| Start here | Go deeper |
| --- | --- |
| [I · Architecture](architecture/README.md) · Follow an order | [Ownership and matching](specifications/order-book.md) · [Design decisions](decisions/README.md) |
| [II · Correctness](correctness.md) · Check the result | [Frozen scenarios](specifications/first-slice-acceptance.md) · [Verification record](slice-one-status.md) |
| [III · Performance](benchmarks/README.md) · Interpret the measurements | [Operation costs](architecture/operation-costs.md) · [Full results](benchmarks/b1-3-baseline.md) |

## Working on Gojupa

Read the [repository rules](../AGENTS.md), then the relevant [specifications](specifications/README.md) and [decision register](decisions/market-scope.md). Check [deferred work](decisions/deferred.md) before extending scope. The three guides explain the implementation. The contracts define its required behavior.

## How I work with AI agents

I use a partial fill to check whether an agent has understood the business rule. A seller who arrived first must keep priority for the unfilled quantity. A plausible market data update can still hide a matching error.

| Step | What a reviewer can check |
| --- | --- |
| Define the rule | The [acceptance contract](specifications/first-slice-acceptance.md) specifies what each participant sees and what must remain in the book. I approve changes to that contract. |
| Bound the task | The [agent instructions](../AGENTS.md) limit work to one approved slice. The [decision register](decisions/market-scope.md) records accepted choices. Agents flag gaps for review. |
| Establish a failure | The [test-driven development skill](../.agents/skills/test-driven-development/SKILL.md) guides the work. The [verification record](slice-one-status.md#evidence-before-matching) shows where the compiled tests failed before matching worked. |
| Check the implementation | The [acceptance tests](../tests/acceptance/slice_one.cpp) check the original order’s identity. The [component tests](../tests/unit/exchange_component.cpp) add a second seller and verify who fills first on the next trade. |
| Review the change | Compare the diff with the approved scope, check that frozen tests stayed unchanged and inspect the results before merging. For performance claims, use the [benchmark contract](specifications/b1-contract.md) and report the workload and limitations. |

### Try reviewing a change

Imagine an agent removes a partially filled sell and reinserts it at the back of the queue. The displayed quantity is still correct. Follow the [FIFO example](correctness.md#three-component-tests) into the [price level](../src/price_level.hpp). Which seller would the next buy reach first?

[Run the checks](specifications/slice-one-tooling.md#reproduce-the-foundation-checks) · [Review known gaps](decisions/deferred.md#test-backlog)

## Reading the history

The public history omits private notes and rewrites author email addresses. The [verification record](slice-one-status.md) uses public commit IDs. Benchmark artifacts keep the original run IDs so the recorded measurements remain traceable. The pilot used a branch revision before the harness was merged.

| Original run reference | Public revision |
| --- | --- |
| Frozen tests `5d42567` | `4d46f7c` |
| Production baseline `4877175` | `7b419f7` |
| Full campaign harness `958dc62` | `d811b73` |
