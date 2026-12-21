#pragma once

#include "domain_types.hpp"
#include "event_delivery.hpp"
#include "order_book.hpp"

#include <expected>
#include <functional>
#include <optional>
#include <unordered_map>

namespace gojupa {

struct NewOrderRequest {
    InstrumentId instrument_id;
    Side side;
    Price price;
    Quantity quantity;
};

using SubmissionResult = std::expected<OrderId, RejectReason>;
using BookRegistry = std::unordered_map<InstrumentId, OrderBook>;
using OrderRoutingTable = std::unordered_map<OrderId, ParticipantId>;

class Exchange {
public:
    explicit Exchange(EventPublisher& publisher) noexcept
        : publisher_{publisher}
    {
    }

    Exchange(const Exchange&) = delete;
    Exchange& operator=(const Exchange&) = delete;
    Exchange(Exchange&&) = delete;
    Exchange& operator=(Exchange&&) = delete;

    [[nodiscard]] std::expected<void, RegistrationError>
    registerInstrument(InstrumentId instrument_id)
    {
        const auto [it, inserted] = books_.try_emplace(instrument_id);
        if (!inserted) {
            return std::unexpected(RegistrationError::duplicate_instrument);
        }
        return {};
    }

    [[nodiscard]] std::optional<BookSnapshot>
    snapshot(InstrumentId instrument_id) const
    {
        const auto it = books_.find(instrument_id);
        if (it == books_.end()) {
            return std::nullopt;
        }
        return it->second.snapshot();
    }

    [[nodiscard]] SubmissionResult newOrder(
        ParticipantId participant_id,
        const NewOrderRequest& request
    )
    {
        const SubmissionGuard guard{in_submission_};

        const auto validated = validateOrder(request);
        if (!validated) {
            // Private RejectionReport publication belongs to S1-03.
            return std::unexpected(validated.error());
        }

        try {
            const OrderId order_id = order_id_generator_.next();
            const Order order{
                .id = order_id,
                .price = request.price,
                .quantity = validated->quantity,
                .side = request.side,
            };

            if (!match_result_) {
                match_result_.emplace(MatchResult{
                    .incoming_order_id = order_id,
                    .incoming_remaining_quantity = Quantity{0},
                    .executions = {},
                });
            }

            OrderBook& book = validated->book.get();
            book.newOrder(order, *match_result_);

            if (match_result_->incoming_order_id != order_id
                || !match_result_->executions.empty()
                || match_result_->incoming_remaining_quantity != Quantity{validated->quantity}) {
                fail_stop();
            }

            if (match_result_->incoming_remaining_quantity > Quantity{0}) {
                const auto [route_it, inserted] = order_owners_.emplace(order_id, participant_id);
                if (!inserted) {
                    fail_stop();
                }

                const AggregateQuantity depth = book.depthAt(order.side, order.price);
                publisher_.publishPublic(DepthUpdate{
                    .instrument_id = request.instrument_id,
                    .price = order.price,
                    .quantity = depth,
                    .side = order.side,
                });
            }

            return order_id;
        } catch (...) {
            fail_stop();
        }
    }

private:
    class SubmissionGuard {
    public:
        explicit SubmissionGuard(bool& active) noexcept
            : active_{active}
        {
            if (active_) {
                fail_stop();
            }
            active_ = true;
        }

        ~SubmissionGuard() noexcept
        {
            active_ = false;
        }

        SubmissionGuard(const SubmissionGuard&) = delete;
        SubmissionGuard& operator=(const SubmissionGuard&) = delete;
        SubmissionGuard(SubmissionGuard&&) = delete;
        SubmissionGuard& operator=(SubmissionGuard&&) = delete;

    private:
        bool& active_;
    };

    struct ValidatedOrderRequest {
        PositiveQuantity quantity;
        std::reference_wrapper<OrderBook> book;
    };

    [[nodiscard]] std::expected<ValidatedOrderRequest, RejectReason>
    validateOrder(const NewOrderRequest& request)
    {
        const auto positive_quantity = PositiveQuantity::from(request.quantity);
        if (!positive_quantity) {
            return std::unexpected(RejectReason::zero_quantity);
        }

        const auto book_it = books_.find(request.instrument_id);
        if (book_it == books_.end()) {
            return std::unexpected(RejectReason::unknown_instrument);
        }

        return ValidatedOrderRequest{
            .quantity = *positive_quantity,
            .book = std::ref(book_it->second),
        };
    }

    EventPublisher& publisher_;
    BookRegistry books_;
    OrderIdGenerator order_id_generator_;
    MatchIdGenerator match_id_generator_;
    OrderRoutingTable order_owners_;
    std::optional<MatchResult> match_result_;
    bool in_submission_{false};
};

}  // namespace gojupa
