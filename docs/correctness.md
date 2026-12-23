# II · Correctness

[Guide](README.md) / Correctness

**A public depth of 3 cannot tell us whether the original sell kept its place.** Replacing it with a new order of the same size would give the same total. We check identity, execution order and event recipients separately.

## Two frozen scenarios

Each starts with the same sell order S1 for 5 at 100 in a fresh book.

| Observation | Buy 2 at 100 | Buy 0 at 100 |
| --- | --- | --- |
| Buyer | Fill for 2, none remaining | One private zero-quantity rejection |
| Seller | Fill for 2 with the same match ID | No event |
| Public feed | Anonymous trade for 2 at 100, ask depth 3 | No event |
| Book | S1 remains with 3 | Unchanged snapshot |

[Acceptance contract](specifications/first-slice-acceptance.md) · [Fixture](../tests/support/slice_one_fixture.hpp) · [Executable cases](../tests/acceptance/slice_one.cpp)

## Three component tests

- **Queue priority.** A sells 5 before B sells 4 at the same price. A buy for 2 leaves A with 3. The next buy for 5 must take A’s remaining 3 before taking 2 from B.
- **Multi-level sweep.** A buy for 12 takes 3 and 4 at 99, then 2 at 100. Its remaining 3 become a bid. A later sell checks that the original buyer receives the resting fill.
- **Rejection isolation.** Invalid orders between trades leave snapshots and ID sequences intact. Zero quantity takes precedence even on an unknown instrument.

[Read the component tests](../tests/unit/exchange_component.cpp) · [Run the checks](specifications/slice-one-tooling.md) · [Review all seven checks and limitations](slice-one-status.md#closeout-evidence)

**Next** · [What changes when the same fills span more prices?](benchmarks/README.md)
