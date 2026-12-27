# Private trading protocol

The [Slice 1 exchange](../slice-one-status.md) runs in memory. A scripted caller drives the [frozen scenarios](first-slice-acceptance.md). The order book has no dependency on sessions, framing or sockets.

## Client-to-exchange wire decision

[Decision D008](../decisions/market-scope.md) replaces the earlier FIX 5.0 plan for private trading. The work proceeds in three steps.

1. **Validate in process.** Pass typed instructions and private reports by value. Use a scripted peer to delay acknowledgements or replay reports. Then connect the same client to the exchange and check outcomes through the client API.
2. **Measure the client.** Measure queue admission as occupancy rises and report processing as order history grows. Keep these results separate from [market timings](../benchmarks/README.md) and end-to-end measurements.
3. **Connect separate processes.** Encode instructions and reports as bounded, length-prefixed binary frames. The codec converts between values and bytes. TCP carries the byte stream.

Before implementing the codec, specify field widths, byte order, versioning, the frame size limit, whether the length includes the header and how to handle malformed frames.

SBE remains a candidate for comparison. FIX could serve as a future gateway. Public market data has a separate distribution decision.
