#pragma once

#include "domain_types.hpp"
#include "price_ladder.hpp"

#include <optional>
#include <vector>

namespace gojupa {

using ExecutionList = std::vector<Execution>;

struct MatchResult {
    OrderId incoming_order_id;
    Quantity incoming_remaining_quantity;
    ExecutionList executions;
};

struct BookSnapshot {
    std::vector<Order> bids;
    std::vector<Order> asks;

    bool operator==(const BookSnapshot&) const = default;
};

class OrderBook {
public:
    void newOrder(const Order& order, MatchResult& result)
    {
        result.executions.clear();
        result.incoming_order_id = order.id;
        result.incoming_remaining_quantity = Quantity{order.quantity};

        if (order.side == Side::buy) {
            matchOrder<Side::buy>(order, result);
        } else if (order.side == Side::sell) {
            matchOrder<Side::sell>(order, result);
        } else {
            fail_stop();
        }
    }

    [[nodiscard]] AggregateQuantity depthAt(Side side, Price price) const
    {
        if (side == Side::buy) {
            return bids_.depthAt(price);
        }
        return asks_.depthAt(price);
    }

    [[nodiscard]] BookSnapshot snapshot() const
    {
        BookSnapshot result;
        for (const Order& order : bids_.ordersDescending()) {
            result.bids.push_back(order);
        }
        for (const Order& order : asks_.ordersAscending()) {
            result.asks.push_back(order);
        }
        return result;
    }

private:
    template <Side IncomingSide>
    [[nodiscard]] std::optional<Price> bestOppositePrice() const noexcept
    {
        if constexpr (IncomingSide == Side::buy) {
            return asks_.lowestPrice();
        } else {
            return bids_.highestPrice();
        }
    }

    template <Side IncomingSide>
    [[nodiscard]] static constexpr bool crosses(Price incoming_price, Price resting_price) noexcept
    {
        if constexpr (IncomingSide == Side::buy) {
            return incoming_price >= resting_price;
        } else {
            return incoming_price <= resting_price;
        }
    }

    template <Side IncomingSide>
    [[nodiscard]] Execution matchBestOpposite(PositiveQuantity requested)
    {
        if constexpr (IncomingSide == Side::buy) {
            return asks_.matchLowestOrder(requested);
        } else {
            return bids_.matchHighestOrder(requested);
        }
    }

    template <Side IncomingSide> void matchOrder(const Order& order, MatchResult& result)
    {
        Quantity remaining{order.quantity};

        while (const auto remaining_positive = PositiveQuantity::from(remaining)) {
            const std::optional<Price> best_opposite = bestOppositePrice<IncomingSide>();
            if (!best_opposite.has_value()) {
                break;
            }

            const Price best_price = *best_opposite;
            if (!crosses<IncomingSide>(order.price, best_price)) {
                break;
            }

            const Execution execution = matchBestOpposite<IncomingSide>(*remaining_positive);
            if (execution.price != best_price) {
                fail_stop();
            }

            remaining -= execution.match.executed_quantity;
            result.executions.push_back(execution);
        }

        if (const auto remaining_positive = PositiveQuantity::from(remaining)) {
            PriceLadder& resting_ladder = IncomingSide == Side::buy ? bids_ : asks_;
            resting_ladder.addRestingOrder(Order{
                .id = order.id,
                .price = order.price,
                .quantity = *remaining_positive,
                .side = IncomingSide,
            });
        }

        result.incoming_remaining_quantity = remaining;
    }

    PriceLadder bids_;
    PriceLadder asks_;
};

}  // namespace gojupa
