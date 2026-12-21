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
    explicit Exchange(EventPublisher& publisher) noexcept : publisher_{publisher}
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

    [[nodiscard]] std::optional<BookSnapshot> snapshot(InstrumentId instrument_id) const
    {
        const auto it = books_.find(instrument_id);
        if (it == books_.end()) {
            return std::nullopt;
        }
        return it->second.snapshot();
    }

    [[nodiscard]] SubmissionResult newOrder(ParticipantId participant_id,
                                            const NewOrderRequest& request)
    {
        const SubmissionGuard guard{in_submission_};

        try {
            const auto validated = validateOrder(request);
            if (!validated) {
                publisher_.publishPrivate(participant_id,
                                          RejectionReport{
                                              .instrument_id = request.instrument_id,
                                              .reason = validated.error(),
                                          });
                return std::unexpected(validated.error());
            }

            const Side opposite_side = oppositeSide(request.side);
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
            MatchResult& match_result = *match_result_;

            OrderBook& book = validated->book.get();
            book.newOrder(order, match_result);

            validateMatchResult(order, match_result);

            if (match_result.incoming_remaining_quantity > Quantity{0}) {
                const auto [route_it, inserted] = order_owners_.emplace(order_id, participant_id);
                if (!inserted) {
                    fail_stop();
                }
            }

            Quantity incoming_remaining{order.quantity};
            for (const Execution& execution : match_result.executions) {
                incoming_remaining -= execution.match.executed_quantity;

                const auto resting_it = order_owners_.find(execution.match.resting_order_id);
                if (resting_it == order_owners_.end()) {
                    fail_stop();
                }
                const ParticipantId resting_owner = resting_it->second;
                const MatchId match_id = match_id_generator_.next();

                const FillReport incoming_fill{
                    .order_id = match_result.incoming_order_id,
                    .match_id = match_id,
                    .execution_price = execution.price,
                    .instrument_id = request.instrument_id,
                    .executed_quantity = execution.match.executed_quantity,
                    .remaining_quantity = incoming_remaining,
                    .side = order.side,
                };
                const FillReport resting_fill{
                    .order_id = execution.match.resting_order_id,
                    .match_id = match_id,
                    .execution_price = execution.price,
                    .instrument_id = request.instrument_id,
                    .executed_quantity = execution.match.executed_quantity,
                    .remaining_quantity = execution.match.resting_remaining_quantity,
                    .side = opposite_side,
                };

                if (resting_fill.isFilled()) {
                    order_owners_.erase(resting_it);
                }

                publisher_.publishPrivate(participant_id, incoming_fill);
                publisher_.publishPrivate(resting_owner, resting_fill);
                publisher_.publishPublic(Trade{
                    .instrument_id = request.instrument_id,
                    .price = execution.price,
                    .quantity = execution.match.executed_quantity,
                    .aggressor_side = order.side,
                });
            }

            if (incoming_remaining != match_result.incoming_remaining_quantity) {
                fail_stop();
            }

            publishDepthUpdates(request.instrument_id, order, opposite_side, book, match_result);

            return order_id;
        } catch (...) {
            fail_stop();
        }
    }

private:
    class SubmissionGuard {
    public:
        explicit SubmissionGuard(bool& active) noexcept : active_{active}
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

    [[nodiscard]] static Side oppositeSide(Side side) noexcept
    {
        if (side == Side::buy) {
            return Side::sell;
        }
        if (side == Side::sell) {
            return Side::buy;
        }
        fail_stop();
    }

    void validateMatchResult(const Order& order, const MatchResult& match_result) const
    {
        if (match_result.incoming_order_id != order.id) {
            fail_stop();
        }

        Quantity reconciled_remaining{order.quantity};
        std::optional<Price> previous_price;
        for (const Execution& execution : match_result.executions) {
            if (execution.match.resting_order_id == order.id) {
                fail_stop();
            }
            if ((order.side == Side::buy && execution.price > order.price) ||
                (order.side == Side::sell && execution.price < order.price)) {
                fail_stop();
            }
            if (previous_price.has_value()) {
                if ((order.side == Side::buy && execution.price < *previous_price) ||
                    (order.side == Side::sell && execution.price > *previous_price)) {
                    fail_stop();
                }
            }
            previous_price = execution.price;
            reconciled_remaining -= execution.match.executed_quantity;
            if (!order_owners_.contains(execution.match.resting_order_id)) {
                fail_stop();
            }
        }

        if (reconciled_remaining != match_result.incoming_remaining_quantity) {
            fail_stop();
        }
    }

    void publishDepthUpdates(InstrumentId instrument_id, const Order& order, Side opposite_side,
                             const OrderBook& book, const MatchResult& match_result)
    {
        std::optional<Price> last_execution_price;
        for (const Execution& execution : match_result.executions) {
            if (!last_execution_price.has_value() || execution.price != *last_execution_price) {
                last_execution_price = execution.price;
                publisher_.publishPublic(DepthUpdate{
                    .instrument_id = instrument_id,
                    .price = execution.price,
                    .quantity = book.depthAt(opposite_side, execution.price),
                    .side = opposite_side,
                });
            }
        }

        if (match_result.incoming_remaining_quantity > Quantity{0}) {
            publisher_.publishPublic(DepthUpdate{
                .instrument_id = instrument_id,
                .price = order.price,
                .quantity = book.depthAt(order.side, order.price),
                .side = order.side,
            });
        }
    }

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
