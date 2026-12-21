#pragma once

#include "exchange.hpp"
#include "support/scenario_trace.hpp"

#include <gtest/gtest.h>

#include <iostream>
#include <optional>
#include <string>

namespace gojupa::test {

class SliceOne : public ::testing::Test {
protected:
    const ParticipantId seller{1};
    const ParticipantId buyer{2};
    const InstrumentId instrument{1};
    const Price price = Price::fromWhole(100);

    RecordingEventSink recorder_;
    EventPublisher publisher_{recorder_};
    Exchange exchange_{publisher_};

    std::optional<OrderId> s1_;
    std::optional<BookSnapshot> before_;
    std::optional<BookSnapshot> after_;

    void SetUp() override
    {
        SCOPED_TRACE("Fixture setup: register instrument and seed S1");
        ASSERT_TRUE(exchange_.registerInstrument(instrument).has_value());
        const auto seed = exchange_.newOrder(seller, {instrument, Side::sell, price, Quantity{5}});
        ASSERT_TRUE(seed.has_value());
        s1_ = *seed;

        before_ = exchange_.snapshot(instrument);
        ASSERT_TRUE(before_.has_value());
        ASSERT_TRUE(before_->bids.empty());
        ASSERT_EQ(before_->asks.size(), 1u);
        const auto& ask = before_->asks.front();
        ASSERT_EQ(ask.id, *s1_);
        ASSERT_EQ(ask.side, Side::sell);
        ASSERT_EQ(ask.price, price);
        ASSERT_EQ(Quantity{ask.quantity}, Quantity{5});

        recorder_.clear();
    }

    SubmissionResult submitBuy(Quantity quantity)
    {
        buy_quantity_ = quantity;
        const auto receipt = exchange_.newOrder(buyer, {instrument, Side::buy, price, quantity});
        after_ = exchange_.snapshot(instrument);
        return receipt;
    }

private:
    std::optional<Quantity> buy_quantity_;

    static std::string describeBook(const std::optional<BookSnapshot>& book)
    {
        if (!book) {
            return "Snapshot unavailable";
        }
        return "Bids " + ::testing::PrintToString(book->bids)
            + "\nAsks " + ::testing::PrintToString(book->asks);
    }

    std::string describeReports(ParticipantId participant) const
    {
        std::string reports;
        for (const auto& event : recorder_.privateEventsFor(participant)) {
            reports += " " + ::testing::PrintToString(event);
        }
        return reports.empty() ? " none" : reports;
    }

    void TearDown() override
    {
        if (!HasFailure()) {
            return;
        }

        const std::string command = buy_quantity_
            ? "B buys " + ::testing::PrintToString(*buy_quantity_) + " at 100 on instrument 1"
            : "Fixture setup (register instrument 1, A sells 5 at 100)";
        const std::string before = buy_quantity_ ? describeBook(before_) : "Not captured";
        const std::string after = describeBook(buy_quantity_ ? after_ : before_);
        const std::string reports = "A" + describeReports(seller) + "\nB" + describeReports(buyer);
        const std::string events = ::testing::PrintToString(recorder_.publicEvents());
        write_scenario_trace(std::cerr, {
            .command = command,
            .book_before = before,
            .book_after = after,
            .executions = "Not exposed by Exchange",
            .private_reports = reports,
            .public_events = events,
        });
    }
};

}  // namespace gojupa::test
