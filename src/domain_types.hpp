#pragma once

#include <compare>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <limits>
#include <optional>
#include <type_traits>

namespace gojupa {

[[noreturn]] inline void fail_stop() noexcept
{
    std::abort();
}

template <typename Tag, std::unsigned_integral Repr> class TaggedId {
public:
    using ValueType = Repr;

    TaggedId() = delete;

    constexpr explicit TaggedId(Repr value) noexcept : value_{value}
    {
    }

    template <std::floating_point T> explicit TaggedId(T) = delete;

    [[nodiscard]] constexpr Repr value() const noexcept
    {
        return value_;
    }

    constexpr bool operator==(const TaggedId&) const noexcept = default;

private:
    Repr value_;
};

struct OrderIdTag {};
struct MatchIdTag {};
struct ParticipantIdTag {};
struct InstrumentIdTag {};

using OrderId = TaggedId<OrderIdTag, std::uint64_t>;
using MatchId = TaggedId<MatchIdTag, std::uint64_t>;
using ParticipantId = TaggedId<ParticipantIdTag, std::uint32_t>;
using InstrumentId = TaggedId<InstrumentIdTag, std::uint32_t>;

static_assert(std::is_trivially_copyable_v<OrderId>);
static_assert(sizeof(OrderId) == sizeof(std::uint64_t));
static_assert(!std::is_default_constructible_v<OrderId>);
static_assert(!std::convertible_to<std::uint64_t, OrderId>);
static_assert(!std::convertible_to<OrderId, std::uint64_t>);

static_assert(std::is_trivially_copyable_v<MatchId>);
static_assert(sizeof(MatchId) == sizeof(std::uint64_t));
static_assert(!std::is_default_constructible_v<MatchId>);
static_assert(!std::convertible_to<std::uint64_t, MatchId>);
static_assert(!std::convertible_to<MatchId, std::uint64_t>);

static_assert(std::is_trivially_copyable_v<ParticipantId>);
static_assert(sizeof(ParticipantId) == sizeof(std::uint32_t));
static_assert(!std::is_default_constructible_v<ParticipantId>);
static_assert(!std::convertible_to<std::uint32_t, ParticipantId>);
static_assert(!std::convertible_to<ParticipantId, std::uint32_t>);

static_assert(std::is_trivially_copyable_v<InstrumentId>);
static_assert(sizeof(InstrumentId) == sizeof(std::uint32_t));
static_assert(!std::is_default_constructible_v<InstrumentId>);
static_assert(!std::convertible_to<std::uint32_t, InstrumentId>);
static_assert(!std::convertible_to<InstrumentId, std::uint32_t>);

template <typename Id>
concept SixtyFourBitIdentifier =
    std::same_as<typename Id::ValueType, std::uint64_t> &&
    std::constructible_from<Id, std::uint64_t> && !std::default_initializable<Id> &&
    !std::convertible_to<std::uint64_t, Id>;

template <SixtyFourBitIdentifier Id> class SequentialIdGenerator {
public:
    SequentialIdGenerator() = default;
    SequentialIdGenerator(const SequentialIdGenerator&) = delete;
    SequentialIdGenerator& operator=(const SequentialIdGenerator&) = delete;
    SequentialIdGenerator(SequentialIdGenerator&&) = delete;
    SequentialIdGenerator& operator=(SequentialIdGenerator&&) = delete;

    [[nodiscard]] Id next() noexcept
    {
        if (exhausted_) {
            fail_stop();
        }
        const std::uint64_t current = next_value_;
        if (next_value_ == std::numeric_limits<std::uint64_t>::max()) {
            exhausted_ = true;
        } else {
            ++next_value_;
        }
        return Id{current};
    }

private:
    std::uint64_t next_value_{0};
    bool exhausted_{false};
};

using OrderIdGenerator = SequentialIdGenerator<OrderId>;
using MatchIdGenerator = SequentialIdGenerator<MatchId>;

class Price {
public:
    static constexpr std::int64_t scale = 1'000'000;

    Price() = delete;

    [[nodiscard]] static constexpr Price fromRaw(std::int64_t raw) noexcept
    {
        return Price{raw};
    }

    template <std::floating_point T> static constexpr Price fromRaw(T) = delete;

    [[nodiscard]] static constexpr Price fromWhole(std::int64_t whole) noexcept
    {
        constexpr std::int64_t min_whole = std::numeric_limits<std::int64_t>::min() / scale;
        constexpr std::int64_t max_whole = std::numeric_limits<std::int64_t>::max() / scale;
        if (whole < min_whole || whole > max_whole) {
            fail_stop();
        }
        return Price{whole * scale};
    }

    template <std::floating_point T> static constexpr Price fromWhole(T) = delete;

    [[nodiscard]] constexpr std::int64_t raw() const noexcept
    {
        return raw_;
    }

    constexpr auto operator<=>(const Price&) const noexcept = default;

private:
    constexpr explicit Price(std::int64_t raw) noexcept : raw_{raw}
    {
    }

    std::int64_t raw_;
};

static_assert(std::is_trivially_copyable_v<Price>);
static_assert(Price::fromWhole(100) == Price::fromRaw(100'000'000));

class PositiveQuantity;

class Quantity {
public:
    Quantity() = delete;

    constexpr explicit Quantity(std::uint32_t value) noexcept : value_{value}
    {
    }

    constexpr explicit Quantity(PositiveQuantity positive) noexcept;

    template <std::floating_point T> explicit Quantity(T) = delete;

    [[nodiscard]] constexpr std::uint32_t value() const noexcept
    {
        return value_;
    }

    constexpr Quantity& operator-=(PositiveQuantity rhs) noexcept;

    constexpr auto operator<=>(const Quantity&) const noexcept = default;

private:
    std::uint32_t value_;
};

class PositiveQuantity {
public:
    PositiveQuantity() = delete;

    [[nodiscard]] static constexpr std::optional<PositiveQuantity> from(Quantity quantity) noexcept
    {
        if (quantity.value() == 0u) {
            return std::nullopt;
        }
        return PositiveQuantity{quantity.value()};
    }

    [[nodiscard]] constexpr std::uint32_t value() const noexcept
    {
        return value_;
    }

    constexpr auto operator<=>(const PositiveQuantity&) const noexcept = default;

private:
    constexpr explicit PositiveQuantity(std::uint32_t value) noexcept : value_{value}
    {
    }

    std::uint32_t value_;
};

constexpr Quantity::Quantity(PositiveQuantity positive) noexcept : value_{positive.value()}
{
}

[[nodiscard]] constexpr Quantity operator-(Quantity lhs, PositiveQuantity rhs) noexcept
{
    if (lhs.value() < rhs.value()) {
        fail_stop();
    }
    return Quantity{lhs.value() - rhs.value()};
}

constexpr Quantity& Quantity::operator-=(PositiveQuantity rhs) noexcept
{
    *this = *this - rhs;
    return *this;
}

[[nodiscard]] constexpr Quantity operator-(PositiveQuantity lhs, PositiveQuantity rhs) noexcept
{
    if (lhs.value() < rhs.value()) {
        fail_stop();
    }
    return Quantity{lhs.value() - rhs.value()};
}

[[nodiscard]] constexpr PositiveQuantity min(PositiveQuantity lhs, PositiveQuantity rhs) noexcept
{
    return lhs <= rhs ? lhs : rhs;
}

class AggregateQuantity {
public:
    AggregateQuantity() = delete;

    constexpr explicit AggregateQuantity(std::uint64_t value) noexcept : value_{value}
    {
    }

    template <std::floating_point T> explicit AggregateQuantity(T) = delete;

    [[nodiscard]] constexpr std::uint64_t value() const noexcept
    {
        return value_;
    }

    constexpr AggregateQuantity& operator+=(PositiveQuantity rhs) noexcept;
    constexpr AggregateQuantity& operator-=(PositiveQuantity rhs) noexcept;

    constexpr auto operator<=>(const AggregateQuantity&) const noexcept = default;

private:
    std::uint64_t value_;
};

[[nodiscard]] constexpr AggregateQuantity operator+(AggregateQuantity lhs,
                                                    PositiveQuantity rhs) noexcept
{
    const auto rhs_value = static_cast<std::uint64_t>(rhs.value());
    if (lhs.value() > std::numeric_limits<std::uint64_t>::max() - rhs_value) {
        fail_stop();
    }
    return AggregateQuantity{lhs.value() + rhs_value};
}

[[nodiscard]] constexpr AggregateQuantity operator-(AggregateQuantity lhs,
                                                    PositiveQuantity rhs) noexcept
{
    const auto rhs_value = static_cast<std::uint64_t>(rhs.value());
    if (lhs.value() < rhs_value) {
        fail_stop();
    }
    return AggregateQuantity{lhs.value() - rhs_value};
}

constexpr AggregateQuantity& AggregateQuantity::operator+=(PositiveQuantity rhs) noexcept
{
    *this = *this + rhs;
    return *this;
}

constexpr AggregateQuantity& AggregateQuantity::operator-=(PositiveQuantity rhs) noexcept
{
    *this = *this - rhs;
    return *this;
}

static_assert(!std::convertible_to<PositiveQuantity, Quantity>);
static_assert(!std::convertible_to<Quantity, PositiveQuantity>);
static_assert(!PositiveQuantity::from(Quantity{0}).has_value());
static_assert(PositiveQuantity::from(Quantity{5}).has_value());

enum class Side : std::uint8_t {
    buy,
    sell,
};

enum class RejectReason : std::uint8_t {
    zero_quantity,
    unknown_instrument,
};

enum class RegistrationError : std::uint8_t {
    duplicate_instrument,
};

struct Order {
    OrderId id;
    Price price;
    PositiveQuantity quantity;
    Side side;

    constexpr bool operator==(const Order&) const noexcept = default;
};

}  // namespace gojupa

template <> struct std::hash<gojupa::OrderId> {
    [[nodiscard]] std::size_t operator()(gojupa::OrderId id) const noexcept
    {
        return std::hash<gojupa::OrderId::ValueType>{}(id.value());
    }
};

template <> struct std::hash<gojupa::InstrumentId> {
    [[nodiscard]] std::size_t operator()(gojupa::InstrumentId id) const noexcept
    {
        return std::hash<gojupa::InstrumentId::ValueType>{}(id.value());
    }
};
