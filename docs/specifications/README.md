# Specifications

Each substantial module gets a contract, invariants, examples, and acceptance criteria. Keep benchmark workload definitions separate from correctness assertions.

The shared [protocol](protocol.md) lives here so the two repositories do not invent separate wire contracts.

- [First-slice acceptance specification](first-slice-acceptance.md): agreed trade and rejection scenarios.
- [Slice 1 domain types](first-slice-domain.md) · order lifecycle and proposed submission API.
- [PriceLevel](price-level.md) · FIFO contract and public update policy.
- [OrderBook](order-book.md) · matching, result ownership, observations, invariants and failure policy.
- [GOR3M](gor3m.md) · benchmark, reference quarters and virtual time.
