#include "exchange.hpp"
#include "support/scenario_trace.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <iostream>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace gojupa::test {

namespace {

[[nodiscard]] PositiveQuantity positive_quantity(std::uint32_t value)
{
    const auto positive = PositiveQuantity::from(Quantity{value});
    if (!positive.has_value()) {
        fail_stop();
    }
    return *positive;
}

[[nodiscard]] Order make_order(OrderId id, Price price, std::uint32_t quantity, Side side)
{
    return Order{
        .id = id,
        .price = price,
        .quantity = positive_quantity(quantity),
        .side = side,
    };
}

struct ExpectedFill {
    OrderId order_id;
    Side side;
    Price price;
    Quantity executed;
    Quantity remaining;
    bool is_filled;
};

struct ExpectedTrade {
    InstrumentId instrument_id;
    Price price;
    Quantity quantity;
    Side aggressor_side;
};

[[nodiscard]] bool same_depth(const DepthUpdate& lhs, const DepthUpdate& rhs) noexcept
{
    // Decompose the complete anonymous payload so adding a private ID breaks compilation.
    const auto& [lhs_instrument, lhs_price, lhs_quantity, lhs_side] = lhs;
    const auto& [rhs_instrument, rhs_price, rhs_quantity, rhs_side] = rhs;
    return lhs_instrument == rhs_instrument && lhs_price == rhs_price &&
           lhs_quantity == rhs_quantity && lhs_side == rhs_side;
}

class ExchangeComponent : public ::testing::Test {
protected:
    const InstrumentId instrument_1{1};
    const InstrumentId instrument_2{2};
    const Price price_99 = Price::fromWhole(99);
    const Price price_100 = Price::fromWhole(100);

    RecordingEventSink recorder_;
    EventPublisher publisher_{recorder_};
    Exchange exchange_{publisher_};

    void SetUp() override
    {
        last_command_ = "Register instrument 1";
        ASSERT_TRUE(exchange_.registerInstrument(instrument_1).has_value());
    }

    void setTraceParticipants(std::initializer_list<ParticipantId> participants)
    {
        trace_participants_.assign(participants.begin(), participants.end());
    }

    [[nodiscard]] SubmissionResult submit(ParticipantId participant, const NewOrderRequest& request,
                                          std::string_view description)
    {
        recorder_.clear();
        last_command_ = std::string{description};
        last_before_ = exchange_.snapshot(instrument_1);
        const SubmissionResult receipt = exchange_.newOrder(participant, request);
        last_after_ = exchange_.snapshot(instrument_1);
        return receipt;
    }

    [[nodiscard]] std::vector<MatchId>
    expectFills(ParticipantId participant, InstrumentId expected_instrument,
                std::initializer_list<ExpectedFill> expected) const
    {
        SCOPED_TRACE("Participant " + std::to_string(participant.value()));
        std::vector<MatchId> match_ids;
        match_ids.reserve(expected.size());

        std::size_t index = 0;
        auto expected_it = expected.begin();
        for (const PrivateEvent& event : recorder_.privateEventsFor(participant)) {
            SCOPED_TRACE("Fill index " + std::to_string(index));
            const auto* fill = std::get_if<FillReport>(&event);
            if (fill == nullptr) {
                ADD_FAILURE() << "Expected FillReport";
            } else if (expected_it != expected.end()) {
                EXPECT_EQ(fill->order_id, expected_it->order_id);
                EXPECT_EQ(fill->instrument_id, expected_instrument);
                EXPECT_EQ(fill->side, expected_it->side);
                EXPECT_EQ(fill->execution_price, expected_it->price);
                EXPECT_EQ(Quantity{fill->executed_quantity}, expected_it->executed);
                EXPECT_EQ(fill->remaining_quantity, expected_it->remaining);
                EXPECT_EQ(fill->isFilled(), expected_it->is_filled);
                match_ids.push_back(fill->match_id);
            }
            ++index;
            if (expected_it != expected.end()) {
                ++expected_it;
            }
        }
        EXPECT_EQ(index, expected.size());
        return match_ids;
    }

    void expectSingleRejection(ParticipantId participant, InstrumentId expected_instrument,
                               RejectReason expected_reason) const
    {
        SCOPED_TRACE("Participant " + std::to_string(participant.value()));
        auto events = recorder_.privateEventsFor(participant);
        ASSERT_EQ(std::ranges::distance(events), 1);
        const auto* rejection = std::get_if<RejectionReport>(&events.front());
        ASSERT_NE(rejection, nullptr);
        // Decompose the complete rejection payload so adding a private ID breaks compilation.
        const auto& [instrument_id, reason] = *rejection;
        EXPECT_EQ(instrument_id, expected_instrument);
        EXPECT_EQ(reason, expected_reason);
    }

    void expectNoPrivateEvents(std::initializer_list<ParticipantId> participants) const
    {
        for (const ParticipantId participant : participants) {
            SCOPED_TRACE("Participant " + std::to_string(participant.value()));
            EXPECT_TRUE(recorder_.privateEventsFor(participant).empty());
        }
    }

    void expectPublicEvents(std::initializer_list<ExpectedTrade> expected_trades,
                            std::initializer_list<DepthUpdate> expected_depths) const
    {
        const std::span<const PublicEvent> events = recorder_.publicEvents();
        EXPECT_EQ(events.size(), expected_trades.size() + expected_depths.size());

        std::vector<Trade> actual_trades;
        std::vector<DepthUpdate> actual_depths;
        for (const PublicEvent& event : events) {
            if (const auto* trade = std::get_if<Trade>(&event)) {
                actual_trades.push_back(*trade);
            } else if (const auto* depth = std::get_if<DepthUpdate>(&event)) {
                actual_depths.push_back(*depth);
            } else {
                ADD_FAILURE() << "Unexpected public event variant alternative";
            }
        }

        EXPECT_EQ(actual_trades.size(), expected_trades.size());
        if (actual_trades.size() == expected_trades.size()) {
            std::size_t index = 0;
            for (const ExpectedTrade& expected : expected_trades) {
                SCOPED_TRACE("Trade index " + std::to_string(index));
                // Decompose the complete anonymous payload so adding a private ID breaks
                // compilation.
                const auto& [instrument_id, price, quantity, aggressor_side] = actual_trades[index];
                EXPECT_EQ(instrument_id, expected.instrument_id);
                EXPECT_EQ(price, expected.price);
                EXPECT_EQ(Quantity{quantity}, expected.quantity);
                EXPECT_EQ(aggressor_side, expected.aggressor_side);
                ++index;
            }
        }

        EXPECT_EQ(actual_depths.size(), expected_depths.size());
        EXPECT_TRUE(std::ranges::is_permutation(actual_depths, expected_depths, same_depth));
    }

    void expectSnapshot(InstrumentId instrument, std::initializer_list<Order> expected_bids,
                        std::initializer_list<Order> expected_asks) const
    {
        const std::optional<BookSnapshot> actual = exchange_.snapshot(instrument);
        if (!actual.has_value()) {
            FAIL() << "Expected snapshot for instrument " << instrument.value();
        }
        EXPECT_EQ(actual->bids, std::vector<Order>(expected_bids));
        EXPECT_EQ(actual->asks, std::vector<Order>(expected_asks));
    }

    void expectBookUnchanged() const
    {
        if (!last_before_.has_value() || !last_after_.has_value()) {
            FAIL() << "Expected engaged before/after snapshots";
        }
        EXPECT_EQ(*last_after_, *last_before_);
    }

    void TearDown() override
    {
        if (!HasFailure()) {
            return;
        }

        const std::string before = describeBook(last_before_);
        const std::string after = describeBook(last_after_);
        const std::string reports = describePrivateReports();
        const std::string events = ::testing::PrintToString(recorder_.publicEvents());
        write_scenario_trace(std::cerr, {
                                            .command = last_command_,
                                            .book_before = before,
                                            .book_after = after,
                                            .executions = "Not exposed by Exchange",
                                            .private_reports = reports,
                                            .public_events = events,
                                        });
    }

private:
    [[nodiscard]] static std::string describeBook(const std::optional<BookSnapshot>& book)
    {
        if (!book.has_value()) {
            return "Snapshot unavailable";
        }
        return "Bids " + ::testing::PrintToString(book->bids) + "\nAsks " +
               ::testing::PrintToString(book->asks);
    }

    [[nodiscard]] std::string describePrivateReports() const
    {
        std::string out;
        for (std::size_t i = 0; i < trace_participants_.size(); ++i) {
            if (i > 0u) {
                out += '\n';
            }
            const ParticipantId participant = trace_participants_[i];
            out += "P" + std::to_string(participant.value()) + ':';
            bool any = false;
            for (const PrivateEvent& event : recorder_.privateEventsFor(participant)) {
                any = true;
                out += ' ' + ::testing::PrintToString(event);
            }
            if (!any) {
                out += " none";
            }
        }
        return out;
    }

    std::vector<ParticipantId> trace_participants_;
    std::string last_command_{"Setup"};
    std::optional<BookSnapshot> last_before_;
    std::optional<BookSnapshot> last_after_;
};

}  // namespace

TEST_F(ExchangeComponent, sweep_rests_residual_rejects_zero_and_empties_book)
{
    const ParticipantId participant_a{1};
    const ParticipantId participant_b{2};
    const ParticipantId participant_c{3};
    const ParticipantId participant_d{4};
    const ParticipantId participant_e{5};
    setTraceParticipants(
        {participant_a, participant_b, participant_c, participant_d, participant_e});

    const auto seed_a =
        submit(participant_a, {instrument_1, Side::sell, price_99, Quantity{3}}, "A sells 3 at 99");
    ASSERT_TRUE(seed_a.has_value());
    const OrderId order_a = *seed_a;

    const auto seed_b =
        submit(participant_b, {instrument_1, Side::sell, price_99, Quantity{4}}, "B sells 4 at 99");
    ASSERT_TRUE(seed_b.has_value());
    const OrderId order_b = *seed_b;
    ASSERT_NE(order_b, order_a);

    const auto seed_c = submit(participant_c, {instrument_1, Side::sell, price_100, Quantity{2}},
                               "C sells 2 at 100");
    ASSERT_TRUE(seed_c.has_value());
    const OrderId order_c = *seed_c;
    ASSERT_NE(order_c, order_a);
    ASSERT_NE(order_c, order_b);

    expectSnapshot(instrument_1, {},
                   {
                       make_order(order_a, price_99, 3u, Side::sell),
                       make_order(order_b, price_99, 4u, Side::sell),
                       make_order(order_c, price_100, 2u, Side::sell),
                   });
    if (HasFailure()) {
        return;
    }

    const auto sweep = submit(participant_d, {instrument_1, Side::buy, price_100, Quantity{12}},
                              "D buys 12 at 100");
    ASSERT_TRUE(sweep.has_value());
    const OrderId order_d = *sweep;
    EXPECT_NE(order_d, order_a);
    EXPECT_NE(order_d, order_b);
    EXPECT_NE(order_d, order_c);

    const std::vector<MatchId> d_matches =
        expectFills(participant_d, instrument_1,
                    {
                        {order_d, Side::buy, price_99, Quantity{3}, Quantity{9}, false},
                        {order_d, Side::buy, price_99, Quantity{4}, Quantity{5}, false},
                        {order_d, Side::buy, price_100, Quantity{2}, Quantity{3}, false},
                    });
    const std::vector<MatchId> a_matches =
        expectFills(participant_a, instrument_1,
                    {{order_a, Side::sell, price_99, Quantity{3}, Quantity{0}, true}});
    const std::vector<MatchId> b_matches =
        expectFills(participant_b, instrument_1,
                    {{order_b, Side::sell, price_99, Quantity{4}, Quantity{0}, true}});
    const std::vector<MatchId> c_matches =
        expectFills(participant_c, instrument_1,
                    {{order_c, Side::sell, price_100, Quantity{2}, Quantity{0}, true}});
    expectNoPrivateEvents({participant_e});

    if (d_matches.size() == 3u && a_matches.size() == 1u && b_matches.size() == 1u &&
        c_matches.size() == 1u) {
        EXPECT_EQ(d_matches[1], MatchId{d_matches[0].value() + 1u});
        EXPECT_EQ(d_matches[2], MatchId{d_matches[1].value() + 1u});
        EXPECT_EQ(a_matches[0], d_matches[0]);
        EXPECT_EQ(b_matches[0], d_matches[1]);
        EXPECT_EQ(c_matches[0], d_matches[2]);
    }

    expectPublicEvents(
        {
            {instrument_1, price_99, Quantity{3}, Side::buy},
            {instrument_1, price_99, Quantity{4}, Side::buy},
            {instrument_1, price_100, Quantity{2}, Side::buy},
        },
        {
            {instrument_1, price_99, AggregateQuantity{0}, Side::sell},
            {instrument_1, price_100, AggregateQuantity{0}, Side::sell},
            {instrument_1, price_100, AggregateQuantity{3}, Side::buy},
        });
    expectSnapshot(instrument_1, {make_order(order_d, price_100, 3u, Side::buy)}, {});
    if (HasFailure()) {
        return;
    }
    const MatchId last_sweep_match = d_matches[2];

    const auto rejected_zero =
        submit(participant_e, {instrument_1, Side::sell, price_99, Quantity{0}}, "E sells 0 at 99");
    ASSERT_FALSE(rejected_zero.has_value());
    EXPECT_EQ(rejected_zero.error(), RejectReason::zero_quantity);
    expectSingleRejection(participant_e, instrument_1, RejectReason::zero_quantity);
    expectNoPrivateEvents({participant_a, participant_b, participant_c, participant_d});
    EXPECT_TRUE(recorder_.publicEvents().empty());
    expectBookUnchanged();
    if (HasFailure()) {
        return;
    }

    const auto follow_up =
        submit(participant_e, {instrument_1, Side::sell, price_99, Quantity{3}}, "E sells 3 at 99");
    ASSERT_TRUE(follow_up.has_value());
    const OrderId order_e = *follow_up;
    EXPECT_EQ(order_e, OrderId{order_d.value() + 1u});

    const std::vector<MatchId> e_matches =
        expectFills(participant_e, instrument_1,
                    {{order_e, Side::sell, price_100, Quantity{3}, Quantity{0}, true}});
    const std::vector<MatchId> d_follow_up_matches =
        expectFills(participant_d, instrument_1,
                    {{order_d, Side::buy, price_100, Quantity{3}, Quantity{0}, true}});
    expectNoPrivateEvents({participant_a, participant_b, participant_c});

    if (e_matches.size() == 1u && d_follow_up_matches.size() == 1u) {
        const MatchId expected_follow_up_match{last_sweep_match.value() + 1u};
        EXPECT_EQ(e_matches[0], expected_follow_up_match);
        EXPECT_EQ(d_follow_up_matches[0], expected_follow_up_match);
    }

    expectPublicEvents({{instrument_1, price_100, Quantity{3}, Side::sell}},
                       {{instrument_1, price_100, AggregateQuantity{0}, Side::buy}});
    expectSnapshot(instrument_1, {}, {});
}

TEST_F(ExchangeComponent, partial_fill_keeps_fifo_front_before_second_seller)
{
    const ParticipantId seller_a{1};
    const ParticipantId seller_b{2};
    const ParticipantId buyer{3};
    setTraceParticipants({seller_a, seller_b, buyer});

    const auto seed_a =
        submit(seller_a, {instrument_1, Side::sell, price_100, Quantity{5}}, "A sells 5 at 100");
    ASSERT_TRUE(seed_a.has_value());
    const OrderId order_a = *seed_a;

    const auto seed_b =
        submit(seller_b, {instrument_1, Side::sell, price_100, Quantity{4}}, "B sells 4 at 100");
    ASSERT_TRUE(seed_b.has_value());
    const OrderId order_b = *seed_b;
    ASSERT_NE(order_b, order_a);

    expectSnapshot(instrument_1, {},
                   {
                       make_order(order_a, price_100, 5u, Side::sell),
                       make_order(order_b, price_100, 4u, Side::sell),
                   });
    if (HasFailure()) {
        return;
    }

    const auto first_buy =
        submit(buyer, {instrument_1, Side::buy, price_100, Quantity{2}}, "Buyer buys 2 at 100");
    ASSERT_TRUE(first_buy.has_value());
    const OrderId buy1_id = *first_buy;
    EXPECT_NE(buy1_id, order_a);
    EXPECT_NE(buy1_id, order_b);

    const std::vector<MatchId> buyer1_matches = expectFills(
        buyer, instrument_1, {{buy1_id, Side::buy, price_100, Quantity{2}, Quantity{0}, true}});
    const std::vector<MatchId> a1_matches =
        expectFills(seller_a, instrument_1,
                    {{order_a, Side::sell, price_100, Quantity{2}, Quantity{3}, false}});
    expectNoPrivateEvents({seller_b});

    if (buyer1_matches.size() == 1u && a1_matches.size() == 1u) {
        EXPECT_EQ(a1_matches[0], buyer1_matches[0]);
    }

    expectPublicEvents({{instrument_1, price_100, Quantity{2}, Side::buy}},
                       {{instrument_1, price_100, AggregateQuantity{7}, Side::sell}});
    expectSnapshot(instrument_1, {},
                   {
                       make_order(order_a, price_100, 3u, Side::sell),
                       make_order(order_b, price_100, 4u, Side::sell),
                   });
    if (HasFailure()) {
        return;
    }
    const MatchId first_match = buyer1_matches[0];

    const auto second_buy =
        submit(buyer, {instrument_1, Side::buy, price_100, Quantity{5}}, "Buyer buys 5 at 100");
    ASSERT_TRUE(second_buy.has_value());
    const OrderId buy2_id = *second_buy;
    EXPECT_NE(buy2_id, order_a);
    EXPECT_NE(buy2_id, order_b);
    EXPECT_NE(buy2_id, buy1_id);

    const std::vector<MatchId> buyer2_matches =
        expectFills(buyer, instrument_1,
                    {
                        {buy2_id, Side::buy, price_100, Quantity{3}, Quantity{2}, false},
                        {buy2_id, Side::buy, price_100, Quantity{2}, Quantity{0}, true},
                    });
    const std::vector<MatchId> a2_matches = expectFills(
        seller_a, instrument_1, {{order_a, Side::sell, price_100, Quantity{3}, Quantity{0}, true}});
    const std::vector<MatchId> b2_matches =
        expectFills(seller_b, instrument_1,
                    {{order_b, Side::sell, price_100, Quantity{2}, Quantity{2}, false}});

    if (buyer2_matches.size() == 2u && a2_matches.size() == 1u && b2_matches.size() == 1u) {
        EXPECT_EQ(buyer2_matches[0], MatchId{first_match.value() + 1u});
        EXPECT_EQ(buyer2_matches[1], MatchId{buyer2_matches[0].value() + 1u});
        EXPECT_EQ(a2_matches[0], buyer2_matches[0]);
        EXPECT_EQ(b2_matches[0], buyer2_matches[1]);
    }

    expectPublicEvents(
        {
            {instrument_1, price_100, Quantity{3}, Side::buy},
            {instrument_1, price_100, Quantity{2}, Side::buy},
        },
        {{instrument_1, price_100, AggregateQuantity{2}, Side::sell}});
    expectSnapshot(instrument_1, {}, {make_order(order_b, price_100, 2u, Side::sell)});
}

TEST_F(ExchangeComponent, interleaved_rejections_preserve_state_and_sequences)
{
    const ParticipantId seller{1};
    const ParticipantId buyer{2};
    setTraceParticipants({seller, buyer});
    ASSERT_FALSE(exchange_.snapshot(instrument_2).has_value());

    const auto seed = submit(seller, {instrument_1, Side::sell, price_100, Quantity{5}},
                             "Seller sells 5 at 100 on instrument 1");
    ASSERT_TRUE(seed.has_value());
    const OrderId sell_id = *seed;
    expectSnapshot(instrument_1, {}, {make_order(sell_id, price_100, 5u, Side::sell)});
    if (HasFailure()) {
        return;
    }

    const auto first_buy = submit(buyer, {instrument_1, Side::buy, price_100, Quantity{2}},
                                  "Buyer buys 2 at 100 on instrument 1");
    ASSERT_TRUE(first_buy.has_value());
    const OrderId buy1_id = *first_buy;
    EXPECT_EQ(buy1_id, OrderId{sell_id.value() + 1u});

    const std::vector<MatchId> buyer1_matches = expectFills(
        buyer, instrument_1, {{buy1_id, Side::buy, price_100, Quantity{2}, Quantity{0}, true}});
    const std::vector<MatchId> seller1_matches = expectFills(
        seller, instrument_1, {{sell_id, Side::sell, price_100, Quantity{2}, Quantity{3}, false}});
    if (buyer1_matches.size() == 1u && seller1_matches.size() == 1u) {
        EXPECT_EQ(seller1_matches[0], buyer1_matches[0]);
    }

    expectPublicEvents({{instrument_1, price_100, Quantity{2}, Side::buy}},
                       {{instrument_1, price_100, AggregateQuantity{3}, Side::sell}});
    expectSnapshot(instrument_1, {}, {make_order(sell_id, price_100, 3u, Side::sell)});
    EXPECT_FALSE(exchange_.snapshot(instrument_2).has_value());
    if (HasFailure()) {
        return;
    }
    const MatchId first_match = buyer1_matches[0];

    const auto unknown_positive = submit(buyer, {instrument_2, Side::buy, price_100, Quantity{1}},
                                         "Buyer buys 1 at 100 on absent instrument 2");
    ASSERT_FALSE(unknown_positive.has_value());
    EXPECT_EQ(unknown_positive.error(), RejectReason::unknown_instrument);
    expectSingleRejection(buyer, instrument_2, RejectReason::unknown_instrument);
    expectNoPrivateEvents({seller});
    EXPECT_TRUE(recorder_.publicEvents().empty());
    expectBookUnchanged();
    EXPECT_FALSE(exchange_.snapshot(instrument_2).has_value());
    if (HasFailure()) {
        return;
    }

    const auto unknown_zero = submit(buyer, {instrument_2, Side::buy, price_100, Quantity{0}},
                                     "Buyer buys 0 at 100 on absent instrument 2");
    ASSERT_FALSE(unknown_zero.has_value());
    EXPECT_EQ(unknown_zero.error(), RejectReason::zero_quantity);
    expectSingleRejection(buyer, instrument_2, RejectReason::zero_quantity);
    expectNoPrivateEvents({seller});
    EXPECT_TRUE(recorder_.publicEvents().empty());
    expectBookUnchanged();
    EXPECT_FALSE(exchange_.snapshot(instrument_2).has_value());
    if (HasFailure()) {
        return;
    }

    const auto second_buy = submit(buyer, {instrument_1, Side::buy, price_100, Quantity{3}},
                                   "Buyer buys remaining 3 at 100 on instrument 1");
    ASSERT_TRUE(second_buy.has_value());
    const OrderId buy2_id = *second_buy;
    EXPECT_EQ(buy2_id, OrderId{buy1_id.value() + 1u});

    const std::vector<MatchId> buyer2_matches = expectFills(
        buyer, instrument_1, {{buy2_id, Side::buy, price_100, Quantity{3}, Quantity{0}, true}});
    const std::vector<MatchId> seller2_matches = expectFills(
        seller, instrument_1, {{sell_id, Side::sell, price_100, Quantity{3}, Quantity{0}, true}});
    if (buyer2_matches.size() == 1u && seller2_matches.size() == 1u) {
        const MatchId expected_second_match{first_match.value() + 1u};
        EXPECT_EQ(buyer2_matches[0], expected_second_match);
        EXPECT_EQ(seller2_matches[0], expected_second_match);
    }

    expectPublicEvents({{instrument_1, price_100, Quantity{3}, Side::buy}},
                       {{instrument_1, price_100, AggregateQuantity{0}, Side::sell}});
    expectSnapshot(instrument_1, {}, {});
    EXPECT_FALSE(exchange_.snapshot(instrument_2).has_value());
}

}  // namespace gojupa::test
