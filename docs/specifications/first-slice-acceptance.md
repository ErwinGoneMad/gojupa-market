# First-slice acceptance specification


## Fixture, reset independently for each scenario

One instrument. Seller A has one known resting limit sell, S1, for 5 units at price 100. Buyer B is a different participant. Set up the seed before capturing scenario outputs; startup events are not part of either assertion.

## A. A buy for 2 partially fills the resting sell

**When** B submits a limit buy of 2 at 100:

- B receives its private fill for 2 at 100 and has no remaining buy quantity. A receives its own private fill for 2 at 100. Do not send either participant's private report to the other.
- The book still contains **S1**, the original sell, with 3 remaining at 100. No replacement sell or residual buy appears. Check the original identity through a book-level observation, not through the public output.
- The public output contains the trade of 2 at 100 and displayed sell depth of 3 at 100. Neither includes private client or order identifiers. Displayed depth is the aggregate displayed quantity at that price; it cannot establish that the original order survived.

**Wrong result this catches:** deleting S1 and inserting a new sell for 3 leaves public depth correct but fails the book assertion.

## B. A zero-quantity buy does not mutate the book

**When** B submits a limit buy of 0 at 100:

- B receives exactly one private rejection. A receives no report for this submission.
- No fill, trade, or public update is emitted.
- The book is unchanged compared with its pre-submission state: same resting orders, identities, prices, and quantities. Compare observable book state, not object bytes.

**Wrong result this catches:** returning the correct rejection while removing or altering S1 still fails.

## Test and implementation boundary

Before implementing matching, turn both cases into reviewable tests. Confirm each fails on its intended behavior, not on unrelated setup, and rerun the same tests unchanged after implementing. Any proposed change to an approved assertion goes back to Erwin separately.

This does not choose containers, message encoding, ACK shape, cross-stream delivery order, multicast, retry/reconnect, or benchmark design.
