# Gojupa market: repository rules

Gojupa is a C++ exchange simulator. The owner approves design, scope, and acceptance tests. Agents implement or challenge that contract; they do not silently rewrite it.

- Start with the relevant [specification](docs/specifications/README.md) and [decisions](docs/decisions/README.md). If a required invariant is unspecified or sources conflict, raise it rather than inventing a guarantee.
- Work on one approved slice at a time. Coordinate file ownership before parallel work. No unrelated refactors, dependencies, services, or agent automation without a concrete reason and approval.
- Record a meaningful failing acceptance case before implementation and verify the same test passes afterward. Do not edit frozen tests to get green. Propose any necessary contract change to the owner separately.
- Prefer readable, idiomatic modern C++. Make ownership, concurrency, and error semantics explicit. Reuse an existing solution unless building it is an agreed learning goal. Remove obsolete code proven to be unused; comments explain invariants and surprising choices, not obvious syntax.
- Keep correctness and performance evidence separate. Report exact commands and unverified checks. Never claim a latency win without comparable measured evidence.
- Use only the skills relevant to the task. Skills provide procedures; they do not expand scope or override approved specs. Humans approve merges.

## C++ coding rules

- **Types and units.** Use distinct types where mixing order IDs, client IDs, prices, or quantities would be a bug. A `using` alias is useful to name a replaceable implementation type, but it does not create type safety. Write quantities and prices in explicit units; do not use binary floating-point comparisons for matching prices. Exact representations and rounding belong in the approved spec.
- **Ownership and lifetime.** Prefer values and RAII. Make borrowing visible and short-lived: do not store a view, pointer, reference, or iterator beyond its owner's guaranteed lifetime or across an invalidating operation. Do not introduce shared ownership without a real shared-lifetime requirement.
- **Boundaries.** Validate and convert external inputs before they can mutate domain state. The book stays independent of FIX, client sessions, and notification routing. Represent business rejection explicitly; do not let an assertion, exception, or log line stand in for the required result. Do not couple deterministic matching to wall-clock time, networking, or storage.
- **Concurrency and latency.** Keep state ownership explicit. Do not add threads, atomics, queues, or lock-free code speculatively. For any proposed hot-path optimization, identify what it removes or bounds, preserve correctness, and measure against a comparable baseline.
- **Style and checks.** Use descriptive names, small interfaces, and standard-library facilities when they clarify intent. Avoid speculative templates, broad formatting churn, and dead code. An optimization is not a reason to weaken tests. Run the existing formatter, build, and tests when available; report what was not run. Do not introduce toolchain, linter, or CI configuration as a side effect of a feature.
