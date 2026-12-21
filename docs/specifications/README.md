# Specifications

See the [implementation checkpoint](../slice-one-status.md) for what runs today. The original acceptance document freezes behavior. The later domain and component contracts settle the C++ interfaces left open at call 3.

Each substantial module gets a contract, invariants, examples, and acceptance criteria. Keep benchmark workload definitions separate from correctness assertions.

The shared [protocol](protocol.md) lives here so the two repositories do not invent separate wire contracts.

- [First-slice acceptance specification](first-slice-acceptance.md): agreed trade and rejection scenarios.
- [Acceptance fixture and assertions](slice-one-fixture.md) · approved Session 12 checks for the same two scenarios.
- [Slice 1 domain types](first-slice-domain.md) · identifiers, quantities and order lifecycle.
- [Exchange](exchange.md) · submission, validation, identity and active routing.
- [Event delivery](event-delivery.md) · publisher, recorder, lifetimes and failure handling.
- [PriceLadder](../decisions/price-ladder.md) · mutation, observation and allocation guarantees. See the [operation charts](../architecture/operation-costs.md).
- [PriceLevel](price-level.md) · FIFO contract and public update policy.
- [OrderBook](order-book.md) · matching, result ownership, observations, invariants and failure policy.
- [Slice 1 checks](slice-one-tooling.md) · GoogleTest plan, CMake presets, CTest labels, diagnostics and staged TDD.
- [GOR3M](gor3m.md) · benchmark, reference quarters and virtual time.
