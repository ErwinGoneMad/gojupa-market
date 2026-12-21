#pragma once

#include "domain_types.hpp"

#include <concepts>
#include <ranges>
#include <span>
#include <variant>
#include <vector>

namespace gojupa {

struct FillReport {
    OrderId order_id;
    MatchId match_id;
    Price execution_price;
    InstrumentId instrument_id;
    PositiveQuantity executed_quantity;
    Quantity remaining_quantity;
    Side side;

    [[nodiscard]] constexpr bool isFilled() const noexcept
    {
        return remaining_quantity == Quantity{0};
    }
};

struct RejectionReport {
    InstrumentId instrument_id;
    RejectReason reason;
};

struct Trade {
    InstrumentId instrument_id;
    Price price;
    PositiveQuantity quantity;
    Side aggressor_side;
};

struct DepthUpdate {
    InstrumentId instrument_id;
    Price price;
    AggregateQuantity quantity;
    Side side;
};

using PrivateEvent = std::variant<FillReport, RejectionReport>;
using PublicEvent = std::variant<Trade, DepthUpdate>;

struct DirectedPrivateEvent {
    ParticipantId recipient;
    PrivateEvent event;
};

class RecordingEventSink {
public:
    void publishPrivate(ParticipantId recipient, const PrivateEvent& event)
    {
        private_events_.push_back(DirectedPrivateEvent{
            .recipient = recipient,
            .event = event,
        });
    }

    void publishPublic(const PublicEvent& event)
    {
        public_events_.push_back(event);
    }

    [[nodiscard]] auto privateEventsFor(ParticipantId participant) const
    {
        return private_events_ |
               std::views::filter([participant](const DirectedPrivateEvent& entry) {
                   return entry.recipient == participant;
               }) |
               std::views::transform([](const DirectedPrivateEvent& entry) -> const PrivateEvent& {
                   return entry.event;
               });
    }

    [[nodiscard]] std::span<const PublicEvent> publicEvents() const noexcept
    {
        return public_events_;
    }

    void clear() noexcept
    {
        private_events_.clear();
        public_events_.clear();
    }

private:
    std::vector<DirectedPrivateEvent> private_events_;
    std::vector<PublicEvent> public_events_;
};

template <typename T>
concept EventSink = requires(T& sink, ParticipantId recipient, const PrivateEvent& private_event,
                             const PublicEvent& public_event) {
    { sink.publishPrivate(recipient, private_event) } -> std::same_as<void>;
    { sink.publishPublic(public_event) } -> std::same_as<void>;
};

template <EventSink Sink> class BasicEventPublisher {
public:
    explicit BasicEventPublisher(Sink& sink) noexcept : sink_{sink}
    {
    }

    BasicEventPublisher(const BasicEventPublisher&) = delete;
    BasicEventPublisher& operator=(const BasicEventPublisher&) = delete;
    BasicEventPublisher(BasicEventPublisher&&) = delete;
    BasicEventPublisher& operator=(BasicEventPublisher&&) = delete;

    void publishPrivate(ParticipantId recipient, const PrivateEvent& event) noexcept
    {
        try {
            sink_.publishPrivate(recipient, event);
        } catch (...) {
            fail_stop();
        }
    }

    void publishPublic(const PublicEvent& event) noexcept
    {
        try {
            sink_.publishPublic(event);
        } catch (...) {
            fail_stop();
        }
    }

private:
    Sink& sink_;
};

using EventPublisher = BasicEventPublisher<RecordingEventSink>;

}  // namespace gojupa
