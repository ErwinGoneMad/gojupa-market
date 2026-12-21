#pragma once

#include "domain_types.hpp"

#include <concepts>
#include <deque>
#include <ranges>

namespace gojupa {

struct MatchExecution {
    OrderId resting_order_id;
    PositiveQuantity executed_quantity;
    Quantity resting_remaining_quantity;
};

template <typename R>
concept ReadOnlyOrderRange =
    std::ranges::input_range<R> && std::same_as<std::ranges::range_reference_t<R>, const Order&>;

class PriceLevel {
public:
    void addRestingOrder(Order order)
    {
        // Check aggregate overflow before mutating the FIFO.
        const AggregateQuantity updated_total = total_quantity_ + order.quantity;
        orders_.push_back(order);
        total_quantity_ = updated_total;
    }

    [[nodiscard]] MatchExecution matchFrontOrder(PositiveQuantity requested)
    {
        if (orders_.empty()) {
            fail_stop();
        }

        Order& front = orders_.front();
        const OrderId resting_order_id = front.id;
        const PositiveQuantity executed = min(requested, front.quantity);
        const Quantity resting_remaining = front.quantity - executed;
        const AggregateQuantity updated_total = total_quantity_ - executed;

        if (const auto remaining_positive = PositiveQuantity::from(resting_remaining)) {
            front.quantity = *remaining_positive;
        } else {
            orders_.pop_front();
        }
        total_quantity_ = updated_total;

        if (orders_.empty() != (total_quantity_ == AggregateQuantity{0})) {
            fail_stop();
        }

        return MatchExecution{
            .resting_order_id = resting_order_id,
            .executed_quantity = executed,
            .resting_remaining_quantity = resting_remaining,
        };
    }

    [[nodiscard]] AggregateQuantity totalQuantity() const noexcept
    {
        return total_quantity_;
    }

    [[nodiscard]] bool empty() const noexcept
    {
        return orders_.empty();
    }

    [[nodiscard]] ReadOnlyOrderRange auto orders() const
    {
        return std::views::all(orders_);
    }

private:
    std::deque<Order> orders_;
    AggregateQuantity total_quantity_{0};
};

}  // namespace gojupa
