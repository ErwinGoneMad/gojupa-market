#pragma once

#include "domain_types.hpp"
#include "price_level.hpp"

#include <concepts>
#include <iterator>
#include <map>
#include <optional>
#include <ranges>

namespace gojupa {

struct Execution {
    Price price;
    MatchExecution match;
};

template <typename T>
concept PriceLadderLike =
    std::default_initializable<T> &&
    requires(T& ladder, const T& observed, Order order, Price price, PositiveQuantity quantity) {
        { observed.lowestPrice() } noexcept -> std::same_as<std::optional<Price>>;
        { observed.highestPrice() } noexcept -> std::same_as<std::optional<Price>>;
        { observed.depthAt(price) } -> std::same_as<AggregateQuantity>;

        { ladder.addRestingOrder(order) } -> std::same_as<void>;
        { ladder.matchLowestOrder(quantity) } -> std::same_as<Execution>;
        { ladder.matchHighestOrder(quantity) } -> std::same_as<Execution>;

        { observed.ordersAscending() } -> ReadOnlyOrderRange;
        { observed.ordersDescending() } -> ReadOnlyOrderRange;
    };

class MapPriceLadder {
public:
    MapPriceLadder() = default;

    [[nodiscard]] std::optional<Price> lowestPrice() const noexcept
    {
        if (levels_.empty()) {
            return std::nullopt;
        }
        return levels_.begin()->first;
    }

    [[nodiscard]] std::optional<Price> highestPrice() const noexcept
    {
        if (levels_.empty()) {
            return std::nullopt;
        }
        return levels_.rbegin()->first;
    }

    [[nodiscard]] AggregateQuantity depthAt(Price price) const
    {
        const auto it = levels_.find(price);
        if (it == levels_.end()) {
            return AggregateQuantity{0};
        }
        return it->second.totalQuantity();
    }

    void addRestingOrder(Order order)
    {
        auto [it, inserted] = levels_.try_emplace(order.price);
        it->second.addRestingOrder(order);
    }

    [[nodiscard]] Execution matchLowestOrder(PositiveQuantity requested)
    {
        if (levels_.empty()) {
            fail_stop();
        }
        return matchAt(levels_.begin(), requested);
    }

    [[nodiscard]] Execution matchHighestOrder(PositiveQuantity requested)
    {
        if (levels_.empty()) {
            fail_stop();
        }
        return matchAt(std::prev(levels_.end()), requested);
    }

    [[nodiscard]] ReadOnlyOrderRange auto ordersAscending() const
    {
        return levels_ | std::views::values |
               std::views::transform([](const PriceLevel& level) { return level.orders(); }) |
               std::views::join;
    }

    [[nodiscard]] ReadOnlyOrderRange auto ordersDescending() const
    {
        return levels_ | std::views::reverse | std::views::values |
               std::views::transform([](const PriceLevel& level) { return level.orders(); }) |
               std::views::join;
    }

private:
    [[nodiscard]] Execution matchAt(std::map<Price, PriceLevel>::iterator it,
                                    PositiveQuantity requested)
    {
        const Price resting_price = it->first;
        const MatchExecution match = it->second.matchFrontOrder(requested);
        if (it->second.empty()) {
            // Erase by known iterator to avoid a second key lookup (D078, D080).
            levels_.erase(it);
        }
        return Execution{
            .price = resting_price,
            .match = match,
        };
    }

    std::map<Price, PriceLevel> levels_;
};

using PriceLadder = MapPriceLadder;
static_assert(PriceLadderLike<PriceLadder>);

}  // namespace gojupa
