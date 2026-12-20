# Calendar spreads and shared liquidity

[Decisions D017–D018](../decisions/market-scope.md) describe the long-term market. These diagrams show economic relationships. Component ownership, thread boundaries and message ordering remain open.

## What does a spread buyer buy?

For this example only, define one spread as **June minus March**, in a 1:1 ratio. Buying one spread puts the buyer long one June future and short one March future. Selling reverses both legs. The months label contracts and both trades happen now. The buyer does not wait until June to buy.

| Resting interest | Bid | Ask |
| --- | --- | --- |
| March | 96.00 × 5 | 96.01 × 4 |
| June | 96.25 × 6 | 96.26 × 3 |

### Implied IN

Even with no direct spread orders, the outright books support two executable prices.

```mermaid
flowchart TD
    JA["June ask 96.26 × 3"] --> A["Spread ask 0.26 × 3"]
    MB["March bid 96.00 × 5"] --> A
    JB["June bid 96.25 × 6"] --> B["Spread bid 0.24 × 4"]
    MA["March ask 96.01 × 4"] --> B
```

A buyer pays 96.26 − 96.00 = **0.26**. The smaller leg caps quantity at three. A seller receives 96.25 − 96.01 = **0.24**, with four available.

If a participant buys two spreads at 0.26, the same execution consumes two June offers and two March bids in contract units. One June contract and three March contracts remain at those prices. The implied offer falls to one spread. The quote has no separate inventory.

### Implied OUT

Start a fresh example. A participant offers two spreads at 0.26. Another offers four March futures at 96.01. Buying the spread and buying March cancels the March exposure, leaving a long June position.

```mermaid
flowchart TD
    S["Direct spread ask 0.26 × 2"] --> J["Implied June ask 96.27 × 2"]
    M["March ask 96.01 × 4"] --> J
    J --> T["Buy one June at 96.27"]
    T --> U["One spread offer remains"]
    T --> V["Three March offers remain"]
```

## Questions for the future contract

- If an outright order consumes the last June offer before a spread buy reaches matching, what can the spread still execute against?
- At equal prices, does direct interest take precedence over implied interest? How are competing implied paths ranked?
- Which combinations may generate quotes, and how do we prevent a quote from depending on itself?
- What should each participant and the public see after a multi-leg execution?

The examples assume compatible ticks and no fees. Leg order, tick rounding, permitted ratios, publication and priority rules still need approval. The [first-slice diagrams](../specifications/first-slice-acceptance.md) remain authoritative for the single-book flow.

[Further reading on implied IN and OUT from CME Group](https://www.cmegroup.com/articles/faqs/faq-globex-implied-equity-index-calendar-spreads.html) uses equity index futures. The numbers here illustrate Gojupa independently.
