#pragma once

#include "domain_types.hpp"
#include "price_ladder.hpp"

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

        // Matching against the opposite ladder belongs to S1-03.
        if (order.side == Side::buy) {
            bids_.addRestingOrder(order);
        } else {
            asks_.addRestingOrder(order);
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
    PriceLadder bids_;
    PriceLadder asks_;
};

}  // namespace gojupa
