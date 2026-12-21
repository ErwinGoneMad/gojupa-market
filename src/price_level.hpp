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

template<typename R>
concept ReadOnlyOrderRange =
    std::ranges::input_range<R> &&
    std::same_as<std::ranges::range_reference_t<R>, const Order&>;

class PriceLevel {
public:
    void addRestingOrder(Order order)
    {
        // Check aggregate overflow before mutating the FIFO.
        const AggregateQuantity updated_total = total_quantity_ + order.quantity;
        orders_.push_back(order);
        total_quantity_ = updated_total;
    }

    // Defined in S1-03 when matching is authorized.
    [[nodiscard]] MatchExecution matchFrontOrder(PositiveQuantity requested);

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
