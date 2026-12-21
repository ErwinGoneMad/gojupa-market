#include "support/slice_one_fixture.hpp"

#include <gtest/gtest.h>

#include <iterator>
#include <variant>

namespace gojupa::test {

TEST_F(SliceOne, buy_two_partially_fills_the_original_sell)
{
    const auto receipt = submitBuy(Quantity{2});
    ASSERT_TRUE(receipt.has_value());
    const OrderId b1 = *receipt;
    EXPECT_NE(b1, *s1_);

    auto buyer_events = recorder_.privateEventsFor(buyer);
    auto seller_events = recorder_.privateEventsFor(seller);
    ASSERT_EQ(std::ranges::distance(buyer_events), 1);
    ASSERT_EQ(std::ranges::distance(seller_events), 1);

    const auto* buy = std::get_if<FillReport>(&buyer_events.front());
    const auto* sell = std::get_if<FillReport>(&seller_events.front());
    ASSERT_NE(buy, nullptr);
    ASSERT_NE(sell, nullptr);

    EXPECT_EQ(buy->order_id, b1);
    EXPECT_EQ(buy->side, Side::buy);
    EXPECT_EQ(buy->instrument_id, instrument);
    EXPECT_EQ(buy->execution_price, price);
    EXPECT_EQ(Quantity{buy->executed_quantity}, Quantity{2});
    EXPECT_EQ(buy->remaining_quantity, Quantity{0});
    EXPECT_TRUE(buy->isFilled());

    EXPECT_EQ(sell->order_id, *s1_);
    EXPECT_EQ(sell->side, Side::sell);
    EXPECT_EQ(sell->instrument_id, instrument);
    EXPECT_EQ(sell->execution_price, price);
    EXPECT_EQ(Quantity{sell->executed_quantity}, Quantity{2});
    EXPECT_EQ(sell->remaining_quantity, Quantity{3});
    EXPECT_FALSE(sell->isFilled());
    EXPECT_EQ(buy->match_id, sell->match_id);

    const auto events = recorder_.publicEvents();
    ASSERT_EQ(events.size(), 2u);
    int trades = 0;
    int updates = 0;
    for (const auto& event : events) {
        // Decompose the complete anonymous payloads so adding an ID breaks compilation.
        if (const auto* trade = std::get_if<Trade>(&event)) {
            ++trades;
            const auto& [instrument_id, execution_price, quantity, aggressor_side] = *trade;
            EXPECT_EQ(instrument_id, instrument);
            EXPECT_EQ(execution_price, price);
            EXPECT_EQ(Quantity{quantity}, Quantity{2});
            EXPECT_EQ(aggressor_side, Side::buy);
        } else if (const auto* depth = std::get_if<DepthUpdate>(&event)) {
            ++updates;
            const auto& [instrument_id, level_price, quantity, side] = *depth;
            EXPECT_EQ(instrument_id, instrument);
            EXPECT_EQ(level_price, price);
            EXPECT_EQ(quantity, AggregateQuantity{3});
            EXPECT_EQ(side, Side::sell);
        }
    }
    EXPECT_EQ(trades, 1);
    EXPECT_EQ(updates, 1);

    ASSERT_TRUE(after_.has_value());
    EXPECT_TRUE(after_->bids.empty());
    ASSERT_EQ(after_->asks.size(), 1u);
    const auto& ask = after_->asks.front();
    EXPECT_EQ(ask.id, *s1_);
    EXPECT_EQ(ask.side, Side::sell);
    EXPECT_EQ(ask.price, price);
    EXPECT_EQ(Quantity{ask.quantity}, Quantity{3});
}

TEST_F(SliceOne, zero_quantity_rejects_without_changing_the_book)
{
    const auto receipt = submitBuy(Quantity{0});
    ASSERT_FALSE(receipt.has_value());
    EXPECT_EQ(receipt.error(), RejectReason::zero_quantity);

    auto buyer_events = recorder_.privateEventsFor(buyer);
    ASSERT_EQ(std::ranges::distance(buyer_events), 1);
    const auto* rejection = std::get_if<RejectionReport>(&buyer_events.front());
    ASSERT_NE(rejection, nullptr);
    const auto& [instrument_id, reason] = *rejection;
    EXPECT_EQ(instrument_id, instrument);
    EXPECT_EQ(reason, RejectReason::zero_quantity);

    EXPECT_TRUE(recorder_.privateEventsFor(seller).empty());
    EXPECT_TRUE(recorder_.publicEvents().empty());
    ASSERT_TRUE(after_.has_value());
    EXPECT_EQ(*after_, *before_);
    EXPECT_TRUE(after_->bids.empty());
    ASSERT_EQ(after_->asks.size(), 1u);
    const auto& ask = after_->asks.front();
    EXPECT_EQ(ask.id, *s1_);
    EXPECT_EQ(ask.side, Side::sell);
    EXPECT_EQ(ask.price, price);
    EXPECT_EQ(Quantity{ask.quantity}, Quantity{5});
}

}  // namespace gojupa::test
