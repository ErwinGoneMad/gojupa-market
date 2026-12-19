# Protocol

## Client-to-exchange wire decision

Use **FIX 5.0** for the order-entry and private-response application messages when the real client is added. This is a boundary protocol: the exchange translates between wire messages and Gojupa's internal commands and outcomes. The book does not parse FIX. This choice does not define the public market-data feed.

[FIX Trading Community's versioning note](https://fixtrading.org/packages/ep016/) distinguishes FIX 5.0 application messages from the FIXT.1.1 session layer. Document the exact dictionary/profile, session behavior, message subset, and library before implementation. Do not silently substitute FIX 4.4 or a later service pack. No QuickFIX library choice, reconnect guarantee, or retry policy is implied.

The [frozen first-slice tests](first-slice-acceptance.md) remain in-process and independent of wire encoding. No protocol code is part of this decision.
