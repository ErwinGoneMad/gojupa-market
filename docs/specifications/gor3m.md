# GOR3M — Gojupa Three-Month Overnight Rate Futures

[Accepted conventions D021–D024](../decisions/market-scope.md) · 2026-12-20

## Benchmark and time

GOR is the synthetic Gojupa Overnight Rate. For the initial model, configure one annual rate at scenario startup, defaulting to **4.00%**. Each simulated business day has the same fixing throughout that scenario. Participant orders determine traded prices. The fixing alone does not set a futures quote or a final settlement price.

The simulation controls calendar time explicitly. Leaving a process running or offline for three real weeks advances the simulated date by zero days. How a scenario is saved and restored remains open.

## What March means

The contract month identifies the start of the reference quarter. Include the third Wednesday of that month and exclude the third Wednesday of the next quarterly month. The boundary date belongs to the later contract.

| Example | First included date | First excluded date | Calendar days |
| --- | --- | --- | ---: |
| GOR3M-H27 | 17 Mar 2027 | 16 Jun 2027 | 91 |
| GOR3M-M27 | 16 Jun 2027 | 15 Sep 2027 | 91 |
| GOR3M-U27 | 15 Sep 2027 | 15 Dec 2027 | 91 |
| GOR3M-Z27 | 15 Dec 2027 | 15 Mar 2028 | 91 |

These labels illustrate the quarterly cycle. Listing depth, wire identifiers, last trading times and settlement dates remain open. Derive dates from the calendar because quarters can differ in length. For example, 15 March to 21 June 2028 spans 98 days.

```mermaid
flowchart TD
    A["Virtual date is 15 June 2027"] --> B{"Does the scenario advance?"}
    B -->|No| C["Date stays in the March quarter"]
    B -->|Advance one day| D["16 June begins the June quarter"]
    D --> E["March observation window has ended"]
```

## Next design question

How do we turn overnight fixings into one annualized rate? Decide averaging versus compounding, the business calendar, weekend and holiday weights, day-count basis and rounding before deriving a settlement example. Quotation, currency, notional and tick economics also remain open.

The [frozen first slice](first-slice-acceptance.md) needs no clock or rate provider.
