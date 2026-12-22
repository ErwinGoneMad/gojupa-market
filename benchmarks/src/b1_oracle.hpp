#pragma once

#include "b1_types.hpp"
#include "domain_types.hpp"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace gojupa::b1 {

struct OracleExecution {
    Price price;
    OrderId resting_order_id;
    PositiveQuantity executed_quantity;
    Quantity resting_remaining_quantity;

    constexpr bool operator==(const OracleExecution&) const noexcept = default;
};

struct OracleMatchResult {
    OrderId incoming_order_id;
    Quantity incoming_remaining_quantity;
    std::vector<OracleExecution> executions;
};

struct OracleSnapshot {
    std::vector<Order> bids;
    std::vector<Order> asks;

    bool operator==(const OracleSnapshot&) const = default;
};

struct OracleFillReport {
    OrderId order_id;
    MatchId match_id;
    Price execution_price;
    InstrumentId instrument_id;
    PositiveQuantity executed_quantity;
    Quantity remaining_quantity;
    Side side;
};

struct OracleRejectionReport {
    InstrumentId instrument_id;
    RejectReason reason;
};

struct OracleTrade {
    InstrumentId instrument_id;
    Price price;
    PositiveQuantity quantity;
    Side aggressor_side;
};

struct OracleDepthUpdate {
    InstrumentId instrument_id;
    Price price;
    AggregateQuantity quantity;
    Side side;
};

using OraclePrivateEvent = std::variant<OracleFillReport, OracleRejectionReport>;
using OraclePublicEvent = std::variant<OracleTrade, OracleDepthUpdate>;

struct OracleDirectedPrivateEvent {
    ParticipantId recipient;
    OraclePrivateEvent event;
};

struct OracleSubmissionOutcome {
    bool accepted{false};
    OrderId order_id{0};
    RejectReason reject_reason{RejectReason::zero_quantity};
    std::uint32_t incoming_remaining{0};
    std::vector<OracleExecution> executions;
    WorkCounts counts;
};

struct SeedOrderSpec {
    InstrumentId instrument_id;
    Side side;
    Price price;
    PositiveQuantity quantity;
    ParticipantId participant_id;
};

struct MeasuredCommandSpec {
    InstrumentId instrument_id;
    Side side;
    Price price;
    Quantity quantity;
    ParticipantId participant_id;
};

// Independent reference price ladder backed strictly by std::vector and linear scans.
class OracleLadder {
public:
    void addRestingOrder(Order order)
    {
        orders_.push_back(order);
    }

    [[nodiscard]] std::optional<Price> lowestPrice() const noexcept
    {
        if (orders_.empty()) {
            return std::nullopt;
        }
        Price best = orders_[0].price;
        for (std::size_t i = 1; i < orders_.size(); ++i) {
            if (orders_[i].price < best) {
                best = orders_[i].price;
            }
        }
        return best;
    }

    [[nodiscard]] std::optional<Price> highestPrice() const noexcept
    {
        if (orders_.empty()) {
            return std::nullopt;
        }
        Price best = orders_[0].price;
        for (std::size_t i = 1; i < orders_.size(); ++i) {
            if (orders_[i].price > best) {
                best = orders_[i].price;
            }
        }
        return best;
    }

    [[nodiscard]] AggregateQuantity depthAt(Price price) const noexcept
    {
        std::uint64_t total = 0;
        for (const Order& order : orders_) {
            if (order.price == price) {
                total += static_cast<std::uint64_t>(order.quantity.value());
            }
        }
        return AggregateQuantity{total};
    }

    [[nodiscard]] OracleExecution matchLowest(PositiveQuantity requested)
    {
        const auto lowest = lowestPrice();
        if (!lowest.has_value()) {
            fail_stop();
        }
        return matchFirstAt(*lowest, requested);
    }

    [[nodiscard]] OracleExecution matchHighest(PositiveQuantity requested)
    {
        const auto highest = highestPrice();
        if (!highest.has_value()) {
            fail_stop();
        }
        return matchFirstAt(*highest, requested);
    }

    [[nodiscard]] std::vector<Order> ordersAscending() const
    {
        std::vector<Order> copy = orders_;
        std::stable_sort(copy.begin(), copy.end(),
                         [](const Order& lhs, const Order& rhs) { return lhs.price < rhs.price; });
        return copy;
    }

    [[nodiscard]] std::vector<Order> ordersDescending() const
    {
        std::vector<Order> copy = orders_;
        std::stable_sort(copy.begin(), copy.end(),
                         [](const Order& lhs, const Order& rhs) { return lhs.price > rhs.price; });
        return copy;
    }

    [[nodiscard]] bool empty() const noexcept
    {
        return orders_.empty();
    }

    [[nodiscard]] std::size_t size() const noexcept
    {
        return orders_.size();
    }

private:
    [[nodiscard]] OracleExecution matchFirstAt(Price target_price, PositiveQuantity requested)
    {
        for (auto it = orders_.begin(); it != orders_.end(); ++it) {
            if (it->price != target_price) {
                continue;
            }
            const OrderId resting_id = it->id;
            const PositiveQuantity executed = min(requested, it->quantity);
            const Quantity remaining = it->quantity - executed;
            if (const auto rem_pos = PositiveQuantity::from(remaining)) {
                it->quantity = *rem_pos;
            } else {
                orders_.erase(it);
            }
            return OracleExecution{
                .price = target_price,
                .resting_order_id = resting_id,
                .executed_quantity = executed,
                .resting_remaining_quantity = remaining,
            };
        }
        fail_stop();
    }

    std::vector<Order> orders_;
};

// Independent reference order book with zero shared code with src/order_book.hpp.
class OracleBook {
public:
    [[nodiscard]] OracleMatchResult newOrder(const Order& order)
    {
        OracleMatchResult result{
            .incoming_order_id = order.id,
            .incoming_remaining_quantity = Quantity{order.quantity},
            .executions = {},
        };

        Quantity remaining{order.quantity};
        while (const auto rem_pos = PositiveQuantity::from(remaining)) {
            if (order.side == Side::buy) {
                const auto best_ask = asks_.lowestPrice();
                if (!best_ask.has_value() || order.price < *best_ask) {
                    break;
                }
                const OracleExecution exec = asks_.matchLowest(*rem_pos);
                remaining -= exec.executed_quantity;
                result.executions.push_back(exec);
            } else {
                const auto best_bid = bids_.highestPrice();
                if (!best_bid.has_value() || order.price > *best_bid) {
                    break;
                }
                const OracleExecution exec = bids_.matchHighest(*rem_pos);
                remaining -= exec.executed_quantity;
                result.executions.push_back(exec);
            }
        }

        if (const auto rem_pos = PositiveQuantity::from(remaining)) {
            Order resting{
                .id = order.id,
                .price = order.price,
                .quantity = *rem_pos,
                .side = order.side,
            };
            if (order.side == Side::buy) {
                bids_.addRestingOrder(resting);
            } else {
                asks_.addRestingOrder(resting);
            }
        }

        result.incoming_remaining_quantity = remaining;
        return result;
    }

    [[nodiscard]] AggregateQuantity depthAt(Side side, Price price) const noexcept
    {
        return side == Side::buy ? bids_.depthAt(price) : asks_.depthAt(price);
    }

    [[nodiscard]] OracleSnapshot snapshot() const
    {
        return OracleSnapshot{
            .bids = bids_.ordersDescending(),
            .asks = asks_.ordersAscending(),
        };
    }

    [[nodiscard]] std::size_t orderCount() const noexcept
    {
        return bids_.size() + asks_.size();
    }

private:
    OracleLadder bids_;
    OracleLadder asks_;
};

// Independent reference exchange backed strictly by std::vector + linear scan.
class OracleExchange {
public:
    bool registerInstrument(InstrumentId instrument_id)
    {
        if (findBook(instrument_id) != nullptr) {
            return false;
        }
        books_.emplace_back(instrument_id, OracleBook{});
        return true;
    }

    [[nodiscard]] std::optional<OracleSnapshot> snapshot(InstrumentId instrument_id) const
    {
        const OracleBook* book = findBook(instrument_id);
        if (book == nullptr) {
            return std::nullopt;
        }
        return book->snapshot();
    }

    [[nodiscard]] AggregateQuantity depthAt(InstrumentId instrument_id, Side side,
                                            Price price) const noexcept
    {
        const OracleBook* book = findBook(instrument_id);
        if (book == nullptr) {
            return AggregateQuantity{0};
        }
        return book->depthAt(side, price);
    }

    [[nodiscard]] OracleSubmissionOutcome newOrder(ParticipantId participant_id,
                                                   InstrumentId instrument_id, Side side,
                                                   Price price, Quantity quantity)
    {
        OracleSubmissionOutcome out;
        out.counts.submissions = 1;

        const auto pos_qty = PositiveQuantity::from(quantity);
        if (!pos_qty.has_value()) {
            private_events_.push_back(OracleDirectedPrivateEvent{
                .recipient = participant_id,
                .event =
                    OracleRejectionReport{
                        .instrument_id = instrument_id,
                        .reason = RejectReason::zero_quantity,
                    },
            });
            out.accepted = false;
            out.reject_reason = RejectReason::zero_quantity;
            out.counts.rejections = 1;
            out.counts.private_events = 1;
            return out;
        }

        OracleBook* book = findBook(instrument_id);
        if (book == nullptr) {
            private_events_.push_back(OracleDirectedPrivateEvent{
                .recipient = participant_id,
                .event =
                    OracleRejectionReport{
                        .instrument_id = instrument_id,
                        .reason = RejectReason::unknown_instrument,
                    },
            });
            out.accepted = false;
            out.reject_reason = RejectReason::unknown_instrument;
            out.counts.rejections = 1;
            out.counts.private_events = 1;
            return out;
        }

        const OrderId order_id{next_order_id_++};
        const Side opposite_side = side == Side::buy ? Side::sell : Side::buy;
        const Order order{
            .id = order_id,
            .price = price,
            .quantity = *pos_qty,
            .side = side,
        };

        OracleMatchResult match = book->newOrder(order);
        if (match.incoming_remaining_quantity > Quantity{0}) {
            owners_.emplace_back(order_id, participant_id);
            out.counts.same_side_depth_keys = 1;
        }

        Quantity incoming_remaining = quantity;
        for (const OracleExecution& exec : match.executions) {
            incoming_remaining -= exec.executed_quantity;
            const auto owner_it = findOwner(exec.resting_order_id);
            if (owner_it == owners_.end()) {
                fail_stop();
            }
            const ParticipantId resting_owner = owner_it->second;
            const MatchId match_id{next_match_id_++};

            private_events_.push_back(OracleDirectedPrivateEvent{
                .recipient = participant_id,
                .event =
                    OracleFillReport{
                        .order_id = order_id,
                        .match_id = match_id,
                        .execution_price = exec.price,
                        .instrument_id = instrument_id,
                        .executed_quantity = exec.executed_quantity,
                        .remaining_quantity = incoming_remaining,
                        .side = side,
                    },
            });
            private_events_.push_back(OracleDirectedPrivateEvent{
                .recipient = resting_owner,
                .event =
                    OracleFillReport{
                        .order_id = exec.resting_order_id,
                        .match_id = match_id,
                        .execution_price = exec.price,
                        .instrument_id = instrument_id,
                        .executed_quantity = exec.executed_quantity,
                        .remaining_quantity = exec.resting_remaining_quantity,
                        .side = opposite_side,
                    },
            });
            public_events_.push_back(OracleTrade{
                .instrument_id = instrument_id,
                .price = exec.price,
                .quantity = exec.executed_quantity,
                .aggressor_side = side,
            });

            if (exec.resting_remaining_quantity == Quantity{0}) {
                owners_.erase(owner_it);
            }

            out.counts.executions += 1;
            out.counts.fills += 2;
            out.counts.trades += 1;
            out.counts.private_events += 2;
            out.counts.public_events += 1;
        }

        std::optional<Price> last_exec_price;
        for (const OracleExecution& exec : match.executions) {
            if (!last_exec_price.has_value() || exec.price != *last_exec_price) {
                last_exec_price = exec.price;
                public_events_.push_back(OracleDepthUpdate{
                    .instrument_id = instrument_id,
                    .price = exec.price,
                    .quantity = book->depthAt(opposite_side, exec.price),
                    .side = opposite_side,
                });
                out.counts.depth_updates += 1;
                out.counts.public_events += 1;
            }
        }

        if (match.incoming_remaining_quantity > Quantity{0}) {
            public_events_.push_back(OracleDepthUpdate{
                .instrument_id = instrument_id,
                .price = price,
                .quantity = book->depthAt(side, price),
                .side = side,
            });
            out.counts.depth_updates += 1;
            out.counts.public_events += 1;
        }

        out.accepted = true;
        out.order_id = order_id;
        out.incoming_remaining = match.incoming_remaining_quantity.value();
        out.executions = std::move(match.executions);
        out.counts.ids_consumed = 1;
        out.counts.incoming_remaining = out.incoming_remaining;
        return out;
    }

    void clearEvents() noexcept
    {
        private_events_.clear();
        public_events_.clear();
    }

    [[nodiscard]] std::size_t privateEventCount() const noexcept
    {
        return private_events_.size();
    }

    [[nodiscard]] std::size_t publicEventCount() const noexcept
    {
        return public_events_.size();
    }

    [[nodiscard]] std::size_t ownerCount() const noexcept
    {
        return owners_.size();
    }

    [[nodiscard]] std::uint64_t nextOrderId() const noexcept
    {
        return next_order_id_;
    }

    [[nodiscard]] const std::vector<OracleDirectedPrivateEvent>& privateEvents() const noexcept
    {
        return private_events_;
    }

    [[nodiscard]] const std::vector<OraclePublicEvent>& publicEvents() const noexcept
    {
        return public_events_;
    }

private:
    [[nodiscard]] OracleBook* findBook(InstrumentId instrument_id) noexcept
    {
        for (auto& [id, book] : books_) {
            if (id == instrument_id) {
                return &book;
            }
        }
        return nullptr;
    }

    [[nodiscard]] const OracleBook* findBook(InstrumentId instrument_id) const noexcept
    {
        for (const auto& [id, book] : books_) {
            if (id == instrument_id) {
                return &book;
            }
        }
        return nullptr;
    }

    [[nodiscard]] std::vector<std::pair<OrderId, ParticipantId>>::iterator
    findOwner(OrderId order_id) noexcept
    {
        for (auto it = owners_.begin(); it != owners_.end(); ++it) {
            if (it->first == order_id) {
                return it;
            }
        }
        return owners_.end();
    }

    std::vector<std::pair<InstrumentId, OracleBook>> books_;
    std::vector<std::pair<OrderId, ParticipantId>> owners_;
    std::uint64_t next_order_id_{0};
    std::uint64_t next_match_id_{0};
    std::vector<OracleDirectedPrivateEvent> private_events_;
    std::vector<OraclePublicEvent> public_events_;
};

[[nodiscard]] inline std::uint64_t digest_snapshot(const OracleSnapshot& snap) noexcept
{
    Fnv1a64 hasher;
    hasher.updateU64(static_cast<std::uint64_t>(snap.bids.size()));
    for (const Order& order : snap.bids) {
        hasher.updateU64(order.id.value());
        hasher.updateI64(order.price.raw());
        hasher.updateU32(order.quantity.value());
        hasher.updateU8(static_cast<std::uint8_t>(order.side));
    }
    hasher.updateU64(static_cast<std::uint64_t>(snap.asks.size()));
    for (const Order& order : snap.asks) {
        hasher.updateU64(order.id.value());
        hasher.updateI64(order.price.raw());
        hasher.updateU32(order.quantity.value());
        hasher.updateU8(static_cast<std::uint8_t>(order.side));
    }
    return hasher.value();
}

[[nodiscard]] inline std::uint64_t
digest_fixture(std::string_view cell_id, std::uint64_t seed,
               const std::vector<SeedOrderSpec>& seed_orders,
               const std::vector<MeasuredCommandSpec>& commands) noexcept
{
    Fnv1a64 hasher;
    hasher.updateString(kGeneratorVersion);
    hasher.updateU64(seed);
    hasher.updateString(cell_id);
    hasher.updateU64(static_cast<std::uint64_t>(seed_orders.size()));
    for (const SeedOrderSpec& s : seed_orders) {
        hasher.updateU32(s.instrument_id.value());
        hasher.updateU8(static_cast<std::uint8_t>(s.side));
        hasher.updateI64(s.price.raw());
        hasher.updateU32(s.quantity.value());
        hasher.updateU32(s.participant_id.value());
    }
    hasher.updateU64(static_cast<std::uint64_t>(commands.size()));
    for (const MeasuredCommandSpec& cmd : commands) {
        hasher.updateU32(cmd.instrument_id.value());
        hasher.updateU8(static_cast<std::uint8_t>(cmd.side));
        hasher.updateI64(cmd.price.raw());
        hasher.updateU32(cmd.quantity.value());
        hasher.updateU32(cmd.participant_id.value());
    }
    return hasher.value();
}

[[nodiscard]] inline std::uint64_t
digest_work(bool accepted, std::uint64_t order_id_or_reject, std::uint32_t incoming_remaining,
            const std::vector<OracleExecution>& executions, const WorkCounts& counts,
            const std::vector<std::pair<std::int64_t, std::uint64_t>>& affected_depths) noexcept
{
    Fnv1a64 hasher;
    hasher.updateU8(accepted ? 1U : 0U);
    hasher.updateU64(order_id_or_reject);
    hasher.updateU64(static_cast<std::uint64_t>(executions.size()));
    hasher.updateU32(incoming_remaining);
    for (const OracleExecution& exec : executions) {
        hasher.updateI64(exec.price.raw());
        hasher.updateU64(exec.resting_order_id.value());
        hasher.updateU32(exec.executed_quantity.value());
        hasher.updateU32(exec.resting_remaining_quantity.value());
    }
    hasher.updateU64(counts.private_events);
    hasher.updateU64(counts.public_events);
    hasher.updateU64(counts.trades);
    hasher.updateU64(counts.depth_updates);
    hasher.updateU64(counts.fills);
    hasher.updateU64(counts.rejections);
    hasher.updateU64(static_cast<std::uint64_t>(affected_depths.size()));
    for (const auto& [price_raw, depth] : affected_depths) {
        hasher.updateI64(price_raw);
        hasher.updateU64(depth);
    }
    return hasher.value();
}

[[nodiscard]] inline std::uint64_t digest_structural_work(
    bool accepted, std::uint64_t reject_reason_or_zero, std::uint32_t incoming_remaining,
    const std::vector<OracleExecution>& executions, const WorkCounts& counts,
    const std::vector<std::pair<std::int64_t, std::uint64_t>>& affected_depths) noexcept
{
    Fnv1a64 hasher;
    hasher.updateU8(accepted ? 1U : 0U);
    hasher.updateU64(accepted ? 0ULL : reject_reason_or_zero);
    hasher.updateU64(static_cast<std::uint64_t>(executions.size()));
    hasher.updateU32(incoming_remaining);
    for (const OracleExecution& exec : executions) {
        hasher.updateI64(exec.price.raw());
        hasher.updateU32(exec.executed_quantity.value());
        hasher.updateU32(exec.resting_remaining_quantity.value());
    }
    hasher.updateU64(counts.executions);
    hasher.updateU64(counts.fills);
    hasher.updateU64(counts.trades);
    hasher.updateU64(counts.depth_updates);
    hasher.updateU64(counts.rejections);
    hasher.updateU64(counts.private_events);
    hasher.updateU64(counts.public_events);
    hasher.updateU64(counts.same_side_depth_keys);
    hasher.updateU64(counts.submissions);
    hasher.updateU64(counts.ids_consumed);
    hasher.updateU32(counts.incoming_remaining);
    hasher.updateU64(static_cast<std::uint64_t>(affected_depths.size()));
    for (const auto& [price_raw, depth] : affected_depths) {
        hasher.updateI64(price_raw);
        hasher.updateU64(depth);
    }
    return hasher.value();
}

[[nodiscard]] inline std::uint64_t digest_structural_sustained(const WorkCounts& counts,
                                                               bool book_empty) noexcept
{
    Fnv1a64 hasher;
    hasher.updateU8(book_empty ? 1U : 0U);
    hasher.updateU64(counts.submissions);
    hasher.updateU64(counts.executions);
    hasher.updateU64(counts.fills);
    hasher.updateU64(counts.trades);
    hasher.updateU64(counts.depth_updates);
    hasher.updateU64(counts.rejections);
    hasher.updateU64(counts.private_events);
    hasher.updateU64(counts.public_events);
    hasher.updateU64(counts.ids_consumed);
    return hasher.value();
}

[[nodiscard]] inline std::uint64_t
digest_work_ladder_read(std::optional<Price> price, std::optional<AggregateQuantity> depth) noexcept
{
    Fnv1a64 hasher;
    if (price.has_value()) {
        hasher.updateU8(1U);
        hasher.updateI64(price->raw());
    } else {
        hasher.updateU8(0U);
        hasher.updateI64(0);
    }
    if (depth.has_value()) {
        hasher.updateU8(1U);
        hasher.updateU64(depth->value());
    } else {
        hasher.updateU8(0U);
        hasher.updateU64(0);
    }
    return hasher.value();
}

[[nodiscard]] inline std::uint64_t digest_work_clear(std::uint64_t cleared_private,
                                                     std::uint64_t cleared_public,
                                                     std::uint64_t post_private,
                                                     std::uint64_t post_public) noexcept
{
    Fnv1a64 hasher;
    hasher.updateU64(cleared_private);
    hasher.updateU64(cleared_public);
    hasher.updateU64(post_private);
    hasher.updateU64(post_public);
    return hasher.value();
}

[[nodiscard]] inline std::optional<std::string> compare_snapshots(const OracleSnapshot& expected,
                                                                  const OracleSnapshot& observed)
{
    if (expected.bids.size() != observed.bids.size()) {
        std::ostringstream oss;
        oss << "bid count mismatch: expected " << expected.bids.size() << ", observed "
            << observed.bids.size();
        return oss.str();
    }
    for (std::size_t i = 0; i < expected.bids.size(); ++i) {
        if (expected.bids[i] != observed.bids[i]) {
            std::ostringstream oss;
            oss << "bid[" << i << "] mismatch: expected (id=" << expected.bids[i].id.value()
                << ", price_raw=" << expected.bids[i].price.raw()
                << ", qty=" << expected.bids[i].quantity.value()
                << "), observed (id=" << observed.bids[i].id.value()
                << ", price_raw=" << observed.bids[i].price.raw()
                << ", qty=" << observed.bids[i].quantity.value() << ")";
            return oss.str();
        }
    }
    if (expected.asks.size() != observed.asks.size()) {
        std::ostringstream oss;
        oss << "ask count mismatch: expected " << expected.asks.size() << ", observed "
            << observed.asks.size();
        return oss.str();
    }
    for (std::size_t i = 0; i < expected.asks.size(); ++i) {
        if (expected.asks[i] != observed.asks[i]) {
            std::ostringstream oss;
            oss << "ask[" << i << "] mismatch: expected (id=" << expected.asks[i].id.value()
                << ", price_raw=" << expected.asks[i].price.raw()
                << ", qty=" << expected.asks[i].quantity.value()
                << "), observed (id=" << observed.asks[i].id.value()
                << ", price_raw=" << observed.asks[i].price.raw()
                << ", qty=" << observed.asks[i].quantity.value() << ")";
            return oss.str();
        }
    }
    return std::nullopt;
}

[[nodiscard]] inline std::optional<std::string> compare_work_counts(const WorkCounts& expected,
                                                                    const WorkCounts& observed)
{
    if (expected == observed) {
        return std::nullopt;
    }
    std::ostringstream oss;
    oss << "work count mismatch: expected " << work_counts_to_json(expected) << ", observed "
        << work_counts_to_json(observed);
    return oss.str();
}

[[nodiscard]] inline std::optional<std::string>
compare_digests(std::string_view label, std::uint64_t expected, std::uint64_t observed)
{
    if (expected == observed) {
        return std::nullopt;
    }
    std::ostringstream oss;
    oss << label << " mismatch: expected " << hex_u64(expected) << ", observed "
        << hex_u64(observed);
    return oss.str();
}

}  // namespace gojupa::b1
