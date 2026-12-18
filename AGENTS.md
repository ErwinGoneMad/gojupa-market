# Gojupa market: repository rules

Gojupa is a C++ exchange simulator. The owner approves design, scope, and acceptance tests. Agents implement or challenge that contract; they do not silently rewrite it.

- Start with the relevant [specification](docs/specifications/README.md) and [decisions](docs/decisions/README.md). If a required invariant is unspecified or sources conflict, raise it rather than inventing a guarantee.
- Work on one approved slice at a time. Coordinate file ownership before parallel work. No unrelated refactors, dependencies, services, or agent automation without a concrete reason and approval.
- Record a meaningful failing acceptance case before implementation and verify the same test passes afterward. Do not edit frozen tests to get green. Propose any necessary contract change to the owner separately.
- Prefer readable, idiomatic modern C++. Make ownership, concurrency, and error semantics explicit. Reuse an existing solution unless building it is an agreed learning goal. Remove obsolete code proven to be unused; comments explain invariants and surprising choices, not obvious syntax.
- Keep correctness and performance evidence separate. Report exact commands and unverified checks. Never claim a latency win without comparable measured evidence.
- Use only the skills relevant to the task. Skills provide procedures; they do not expand scope or override approved specs. Humans approve merges.
