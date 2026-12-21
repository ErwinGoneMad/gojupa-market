#pragma once

#include "domain_types.hpp"
#include "price_level.hpp"

#include <concepts>
#include <map>
#include <optional>
#include <ranges>

namespace gojupa {

struct Execution {
    Price price;
    MatchExecution match;
};

template<typename T>
concept PriceLadderLike =
    std::default_initializable<T> &&
    requires(
        T& ladder,
        const T& observed,
        Order order,
        Price price,
        PositiveQuantity quantity
    ) {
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

    // Defined in S1-03 when matching is authorized.
    [[nodiscard]] Execution matchLowestOrder(PositiveQuantity requested);
    [[nodiscard]] Execution matchHighestOrder(PositiveQuantity requested);

    [[nodiscard]] ReadOnlyOrderRange auto ordersAscending() const
    {
        return levels_
            | std::views::values
            | std::views::transform([](const PriceLevel& level) {
                return level.orders();
            })
            | std::views::join;
    }

    [[nodiscard]] ReadOnlyOrderRange auto ordersDescending() const
    {
        return levels_
            | std::views::reverse
            | std::views::values
            | std::views::transform([](const PriceLevel& level) {
                return level.orders();
            })
            | std::views::join;
    }

private:
    std::map<Price, PriceLevel> levels_;
};

using PriceLadder = MapPriceLadder;
static_assert(PriceLadderLike<PriceLadder>);

}  // namespace gojupa
