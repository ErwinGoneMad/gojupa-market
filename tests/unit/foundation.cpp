#include "exchange.hpp"

#include <gtest/gtest.h>

namespace gojupa::test {

TEST(Foundation, registered_book_rests_the_sell_with_its_assigned_id)
{
    RecordingEventSink recorder;
    EventPublisher publisher{recorder};
    Exchange exchange{publisher};

    const InstrumentId instrument{1};
    const ParticipantId seller{1};
    const Price price = Price::fromWhole(100);

    ASSERT_TRUE(exchange.registerInstrument(instrument).has_value());
    const auto initial = exchange.snapshot(instrument);
    ASSERT_TRUE(initial.has_value());
    ASSERT_TRUE(initial->bids.empty());
    ASSERT_TRUE(initial->asks.empty());

    const auto seed = exchange.newOrder(seller, {instrument, Side::sell, price, Quantity{5}});
    ASSERT_TRUE(seed.has_value());
    const OrderId s1 = *seed;

    const auto seeded = exchange.snapshot(instrument);
    ASSERT_TRUE(seeded.has_value());
    EXPECT_TRUE(seeded->bids.empty());
    ASSERT_EQ(seeded->asks.size(), 1u);
    const auto& ask = seeded->asks.front();
    EXPECT_EQ(ask.id, s1);
    EXPECT_EQ(ask.side, Side::sell);
    EXPECT_EQ(ask.price, price);
    EXPECT_EQ(Quantity{ask.quantity}, Quantity{5});

    EXPECT_TRUE(initial->bids.empty());
    EXPECT_TRUE(initial->asks.empty());
}

}  // namespace gojupa::test
