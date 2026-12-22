#pragma once

#include "b1_oracle.hpp"
#include "b1_types.hpp"
#include "domain_types.hpp"
#include "event_delivery.hpp"
#include "exchange.hpp"
#include "order_book.hpp"
#include "price_ladder.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <ranges>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace gojupa::b1 {

inline constexpr InstrumentId kLocalInstrument{1U};
inline constexpr InstrumentId kRemoteInstrument{2U};
inline constexpr InstrumentId kUnknownInstrument{999U};
inline constexpr std::uint64_t kPrimingIdsConsumed = 65ULL;
inline constexpr std::size_t kExpectedCellCount = 278U;

[[nodiscard]] inline ParticipantId maker_participant(std::size_t idx) noexcept
{
    return ParticipantId{1U + static_cast<std::uint32_t>(idx % 8U)};
}

[[nodiscard]] inline ParticipantId taker_participant(std::size_t idx) noexcept
{
    return ParticipantId{101U + static_cast<std::uint32_t>(idx % 8U)};
}

[[nodiscard]] inline Side opposite_side(Side side) noexcept
{
    return side == Side::buy ? Side::sell : Side::buy;
}

[[nodiscard]] inline std::string_view side_name(Side side) noexcept
{
    return side == Side::buy ? "buy" : "sell";
}

[[nodiscard]] inline PositiveQuantity must_positive(std::uint32_t value) noexcept
{
    const auto pos = PositiveQuantity::from(Quantity{value});
    if (!pos.has_value()) {
        fail_stop();
    }
    return *pos;
}

[[nodiscard]] inline OracleSnapshot to_oracle_snapshot(const BookSnapshot& snap)
{
    return OracleSnapshot{
        .bids = snap.bids,
        .asks = snap.asks,
    };
}

[[nodiscard]] inline OracleSnapshot ladder_to_oracle_snapshot(const PriceLadder& ladder,
                                                              Side stored_side)
{
    OracleSnapshot snap;
    if (stored_side == Side::buy) {
        for (const Order& order : ladder.ordersDescending()) {
            snap.bids.push_back(order);
        }
    } else {
        for (const Order& order : ladder.ordersAscending()) {
            snap.asks.push_back(order);
        }
    }
    return snap;
}

[[nodiscard]] inline OracleSnapshot oracle_ladder_to_snapshot(const OracleLadder& ladder,
                                                              Side stored_side)
{
    if (stored_side == Side::buy) {
        return OracleSnapshot{.bids = ladder.ordersDescending(), .asks = {}};
    }
    return OracleSnapshot{.bids = {}, .asks = ladder.ordersAscending()};
}

[[nodiscard]] inline std::uint64_t depth_from_snapshot(const OracleSnapshot& snap, Side side,
                                                       Price price) noexcept
{
    const auto& orders = side == Side::buy ? snap.bids : snap.asks;
    std::uint64_t total = 0;
    for (const Order& order : orders) {
        if (order.price == price) {
            total += static_cast<std::uint64_t>(order.quantity.value());
        }
    }
    return total;
}

struct SinkEventSummary {
    std::uint64_t fills{0};
    std::uint64_t rejections{0};
    std::uint64_t trades{0};
    std::uint64_t depth_updates{0};
    std::uint64_t private_events{0};
    std::uint64_t public_events{0};
    std::vector<FillReport> observed_fills;
    std::optional<RejectReason> last_rejection{};
};

[[nodiscard]] inline SinkEventSummary summarize_sink(const RecordingEventSink& sink)
{
    SinkEventSummary summary;
    for (std::uint32_t p = 1U; p <= 8U; ++p) {
        for (const PrivateEvent& ev : sink.privateEventsFor(ParticipantId{p})) {
            summary.private_events += 1U;
            if (const auto* fill = std::get_if<FillReport>(&ev)) {
                summary.fills += 1U;
                summary.observed_fills.push_back(*fill);
            } else if (const auto* rej = std::get_if<RejectionReport>(&ev)) {
                summary.rejections += 1U;
                summary.last_rejection = rej->reason;
            }
        }
    }
    for (std::uint32_t p = 101U; p <= 108U; ++p) {
        for (const PrivateEvent& ev : sink.privateEventsFor(ParticipantId{p})) {
            summary.private_events += 1U;
            if (const auto* fill = std::get_if<FillReport>(&ev)) {
                summary.fills += 1U;
                summary.observed_fills.push_back(*fill);
            } else if (const auto* rej = std::get_if<RejectionReport>(&ev)) {
                summary.rejections += 1U;
                summary.last_rejection = rej->reason;
            }
        }
    }
    for (const PublicEvent& ev : sink.publicEvents()) {
        summary.public_events += 1U;
        if (std::holds_alternative<Trade>(ev)) {
            summary.trades += 1U;
        } else if (std::holds_alternative<DepthUpdate>(ev)) {
            summary.depth_updates += 1U;
        }
    }
    return summary;
}

[[nodiscard]] inline std::pair<std::uint64_t, std::uint64_t>
count_sink_events(const RecordingEventSink& sink)
{
    std::uint64_t priv = 0;
    for (std::uint32_t p = 1U; p <= 8U; ++p) {
        priv += static_cast<std::uint64_t>(
            std::ranges::distance(sink.privateEventsFor(ParticipantId{p})));
    }
    for (std::uint32_t p = 101U; p <= 108U; ++p) {
        priv += static_cast<std::uint64_t>(
            std::ranges::distance(sink.privateEventsFor(ParticipantId{p})));
    }
    return {priv, static_cast<std::uint64_t>(sink.publicEvents().size())};
}

// Reconstruct execution list from recorded taker FillReports (for exchange work_digest parity).
[[nodiscard]] inline std::vector<OracleExecution>
extract_executions_from_sink(const RecordingEventSink& sink, ParticipantId taker,
                             OrderId incoming_id)
{
    struct RestingInfo {
        OrderId order_id;
        Quantity remaining_quantity;
    };
    std::vector<std::pair<std::uint64_t, RestingInfo>> resting_by_match;
    for (std::uint32_t p = 1U; p <= 8U; ++p) {
        for (const PrivateEvent& ev : sink.privateEventsFor(ParticipantId{p})) {
            if (const auto* fill = std::get_if<FillReport>(&ev)) {
                if (fill->order_id != incoming_id) {
                    resting_by_match.emplace_back(
                        fill->match_id.value(), RestingInfo{
                                                    .order_id = fill->order_id,
                                                    .remaining_quantity = fill->remaining_quantity,
                                                });
                }
            }
        }
    }
    for (std::uint32_t p = 101U; p <= 108U; ++p) {
        for (const PrivateEvent& ev : sink.privateEventsFor(ParticipantId{p})) {
            if (const auto* fill = std::get_if<FillReport>(&ev)) {
                if (fill->order_id != incoming_id) {
                    resting_by_match.emplace_back(
                        fill->match_id.value(), RestingInfo{
                                                    .order_id = fill->order_id,
                                                    .remaining_quantity = fill->remaining_quantity,
                                                });
                }
            }
        }
    }

    std::vector<std::pair<std::uint64_t, OracleExecution>> keyed;
    for (const PrivateEvent& ev : sink.privateEventsFor(taker)) {
        if (const auto* fill = std::get_if<FillReport>(&ev)) {
            if (fill->order_id == incoming_id) {
                OrderId rest_id{0};
                Quantity rest_rem{0};
                for (const auto& [mid, info] : resting_by_match) {
                    if (mid == fill->match_id.value()) {
                        rest_id = info.order_id;
                        rest_rem = info.remaining_quantity;
                        break;
                    }
                }
                keyed.emplace_back(fill->match_id.value(),
                                   OracleExecution{
                                       .price = fill->execution_price,
                                       .resting_order_id = rest_id,
                                       .executed_quantity = fill->executed_quantity,
                                       .resting_remaining_quantity = rest_rem,
                                   });
            }
        }
    }
    std::sort(keyed.begin(), keyed.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<OracleExecution> execs;
    execs.reserve(keyed.size());
    for (auto& [mid, ex] : keyed) {
        (void)mid;
        execs.push_back(ex);
    }
    return execs;
}

inline void register_local_checked(Exchange& exchange)
{
    if (!exchange.registerInstrument(kLocalInstrument).has_value()) {
        fail_stop();
    }
}

inline void register_remote_checked(Exchange& exchange)
{
    if (!exchange.registerInstrument(kRemoteInstrument).has_value()) {
        fail_stop();
    }
}

// Standard steady-state Exchange priming (Section 3.2):
// Rest 64 unit sells across 16 ascending prices on InstrumentId{1}, buy 64 at the top price,
// leaving book and order_owners_ empty, then clear the sink.
inline void prime_exchange(Exchange& exchange, RecordingEventSink& sink)
{
    for (std::size_t i = 0; i < 64U; ++i) {
        const auto res = exchange.newOrder(
            maker_participant(i),
            NewOrderRequest{
                .instrument_id = kLocalInstrument,
                .side = Side::sell,
                .price = Price::fromWhole(kBasePriceTick + static_cast<std::int64_t>(i / 4U)),
                .quantity = Quantity{1U},
            });
        if (!res.has_value()) {
            fail_stop();
        }
    }
    const auto sweep =
        exchange.newOrder(taker_participant(0U), NewOrderRequest{
                                                     .instrument_id = kLocalInstrument,
                                                     .side = Side::buy,
                                                     .price = Price::fromWhole(kBasePriceTick + 15),
                                                     .quantity = Quantity{64U},
                                                 });
    if (!sweep.has_value()) {
        fail_stop();
    }
    sink.clear();
}

inline void prime_oracle_exchange(OracleExchange& oracle)
{
    for (std::size_t i = 0; i < 64U; ++i) {
        const auto res = oracle.newOrder(
            maker_participant(i), kLocalInstrument, Side::sell,
            Price::fromWhole(kBasePriceTick + static_cast<std::int64_t>(i / 4U)), Quantity{1U});
        if (!res.accepted) {
            fail_stop();
        }
    }
    const auto sweep = oracle.newOrder(taker_participant(0U), kLocalInstrument, Side::buy,
                                       Price::fromWhole(kBasePriceTick + 15), Quantity{64U});
    if (!sweep.accepted) {
        fail_stop();
    }
    oracle.clearEvents();
}

enum class CellKind : std::uint8_t {
    q1_insert,
    q1_match_state,
    q6_ladder_read,
    q2_sweep,
    q3_prior_h,
    q3_grow_warm,
    q4_routing,
    q5_snapshot,
    q5_recorder_clear,
    ctrl_rejection,
    sustained_cycle,
};

struct CellSpec {
    CellMeta meta;
    CellKind kind{CellKind::q1_insert};
    Side incoming_side{Side::buy};
    std::string sub_variant;
    std::uint32_t sweep_f{0};
    std::uint32_t sweep_l{0};
    std::uint32_t orders_per_price{0};
    bool residual{false};
    bool is_growing{false};
    bool is_destroy{false};
    std::uint32_t clear_f{0};
    std::uint32_t clear_l{0};
    bool clear_sustained{false};
};

[[nodiscard]] inline std::string make_cell_id(std::string_view group, BoundaryKind boundary,
                                              std::string_view variant, std::string_view side,
                                              std::string_view params)
{
    std::ostringstream oss;
    oss << group << "__" << boundary_name(boundary) << "__" << variant << "__" << side << "__"
        << params;
    return oss.str();
}

[[nodiscard]] inline std::vector<CellSpec> build_catalog()
{
    std::vector<CellSpec> catalog;
    catalog.reserve(kExpectedCellCount);

    constexpr std::array<std::uint32_t, 4> kScales{1U, 16U, 64U, 256U};
    constexpr std::array<Side, 2> kSides{Side::buy, Side::sell};
    constexpr std::array<BoundaryKind, 3> kAllBoundaries{
        BoundaryKind::ladder,
        BoundaryKind::book,
        BoundaryKind::exchange,
    };
    constexpr std::array<BoundaryKind, 2> kBookExchange{
        BoundaryKind::book,
        BoundaryKind::exchange,
    };

    // Group 1: q1_insert (48 cells).
    for (const BoundaryKind boundary : kAllBoundaries) {
        for (const Side side : kSides) {
            for (const std::uint32_t p : kScales) {
                for (const std::string_view variant :
                     {"insert_existing_level", "insert_new_level"}) {
                    const std::string params = "P=" + std::to_string(p) + "_N=512";
                    CellSpec spec;
                    spec.kind = CellKind::q1_insert;
                    spec.incoming_side = side;
                    spec.sub_variant = std::string(variant);
                    spec.meta.group = "q1_insert";
                    spec.meta.boundary = boundary;
                    spec.meta.variant = std::string(variant);
                    spec.meta.side = std::string(side_name(side));
                    spec.meta.params = params;
                    spec.meta.cell_id =
                        make_cell_id("q1_insert", boundary, variant, side_name(side), params);
                    spec.meta.pair_key = "q1_insert__" + std::string(boundary_name(boundary)) +
                                         "__" + std::string(side_name(side)) +
                                         "__P=" + std::to_string(p);
                    spec.meta.planned_mode = boundary == BoundaryKind::ladder
                                                 ? MeasurementMode::batched_mean
                                                 : MeasurementMode::single_op;
                    spec.meta.price_levels = p;
                    spec.meta.total_orders = 512U;
                    spec.meta.private_capacity_status =
                        boundary == BoundaryKind::exchange ? "unknown" : "n/a";
                    if (spec.meta.planned_mode == MeasurementMode::batched_mean) {
                        spec.meta.notes.push_back(
                            "Multi-instance batch touches more cache lines than a single hot "
                            "instance");
                    }
                    catalog.push_back(std::move(spec));
                }
            }
        }
    }

    // Group 2: q1_match_state (72 cells).
    for (const BoundaryKind boundary : kAllBoundaries) {
        for (const Side side : kSides) {
            for (const std::uint32_t p : kScales) {
                for (const std::string_view variant :
                     {"match_partial", "match_full_with_successor", "match_last_order_removed"}) {
                    const std::uint32_t n =
                        (variant == "match_last_order_removed" && p == 1U) ? 1U : 512U;
                    const std::string params = "P=" + std::to_string(p) + "_N=" + std::to_string(n);
                    CellSpec spec;
                    spec.kind = CellKind::q1_match_state;
                    spec.incoming_side = side;
                    spec.sub_variant = std::string(variant);
                    spec.meta.group = "q1_match_state";
                    spec.meta.boundary = boundary;
                    spec.meta.variant = std::string(variant);
                    spec.meta.side = std::string(side_name(side));
                    spec.meta.params = params;
                    spec.meta.cell_id =
                        make_cell_id("q1_match_state", boundary, variant, side_name(side), params);
                    spec.meta.pair_key = "q1_match_state__" + std::string(boundary_name(boundary)) +
                                         "__" + std::string(side_name(side)) +
                                         "__P=" + std::to_string(p);
                    spec.meta.planned_mode = boundary == BoundaryKind::ladder
                                                 ? MeasurementMode::batched_mean
                                                 : MeasurementMode::single_op;
                    spec.meta.d080 = boundary == BoundaryKind::ladder
                                         ? D080Kind::no_alloc_free_allowed
                                         : D080Kind::none;
                    spec.meta.price_levels = p;
                    spec.meta.total_orders = n;
                    spec.meta.private_capacity_status =
                        boundary == BoundaryKind::exchange ? "unknown" : "n/a";
                    if (variant == "match_last_order_removed" && p == 1U) {
                        spec.meta.notes.push_back(
                            "N=1 mathematically forced at P=1 for match_last_order_removed");
                    }
                    if (variant == "match_partial") {
                        spec.meta.notes.push_back("front_qty=" +
                                                  std::to_string(kPartialFillFrontQty));
                    }
                    if (spec.meta.planned_mode == MeasurementMode::batched_mean) {
                        spec.meta.notes.push_back(
                            "Multi-instance batch touches more cache lines than a single hot "
                            "instance");
                    }
                    catalog.push_back(std::move(spec));
                }
            }
        }
    }

    // Group 3: q6_ladder_reads (19 cells).
    for (const std::string_view variant :
         {"lowest_price_empty", "highest_price_empty", "depth_at_empty_miss"}) {
        CellSpec spec;
        spec.kind = CellKind::q6_ladder_read;
        spec.incoming_side = Side::sell;
        spec.sub_variant = std::string(variant);
        spec.meta.group = "q6_ladder_reads";
        spec.meta.boundary = BoundaryKind::ladder;
        spec.meta.variant = std::string(variant);
        spec.meta.side = "both";
        spec.meta.params = "P=0_N=0";
        spec.meta.cell_id =
            make_cell_id("q6_ladder_reads", BoundaryKind::ladder, variant, "both", "P=0_N=0");
        spec.meta.pair_key = "q6_ladder_reads__empty";
        spec.meta.planned_mode = MeasurementMode::batched_mean;
        spec.meta.d080 = D080Kind::no_alloc_no_free;
        spec.meta.price_levels = 0U;
        spec.meta.total_orders = 0U;
        spec.meta.notes.push_back(
            "Multi-instance/repeated batch touches steady cache; D080 requires 0 alloc and 0 free");
        catalog.push_back(std::move(spec));
    }
    for (const std::uint32_t p : kScales) {
        for (const std::string_view variant :
             {"lowest_price_occupied", "highest_price_occupied", "depth_at_hit", "depth_at_miss"}) {
            const std::string params = "P=" + std::to_string(p) + "_N=512";
            CellSpec spec;
            spec.kind = CellKind::q6_ladder_read;
            spec.incoming_side = Side::sell;
            spec.sub_variant = std::string(variant);
            spec.meta.group = "q6_ladder_reads";
            spec.meta.boundary = BoundaryKind::ladder;
            spec.meta.variant = std::string(variant);
            spec.meta.side = "both";
            spec.meta.params = params;
            spec.meta.cell_id =
                make_cell_id("q6_ladder_reads", BoundaryKind::ladder, variant, "both", params);
            spec.meta.pair_key = "q6_ladder_reads__P=" + std::to_string(p);
            spec.meta.planned_mode = MeasurementMode::batched_mean;
            spec.meta.d080 = D080Kind::no_alloc_no_free;
            spec.meta.price_levels = p;
            spec.meta.total_orders = 512U;
            if (variant == "depth_at_miss" && p == 1U) {
                spec.meta.notes.push_back(
                    "Adjacent miss at 1001 because no interior key exists for P=1");
            }
            spec.meta.notes.push_back("D080 requires 0 alloc and 0 free");
            catalog.push_back(std::move(spec));
        }
    }

    // Group 4: q2_sweep_grid (80 cells).
    constexpr std::array<std::pair<std::uint32_t, std::uint32_t>, 10> kSweepPairs{{
        {1U, 1U},
        {4U, 1U},
        {4U, 4U},
        {16U, 1U},
        {16U, 4U},
        {16U, 16U},
        {64U, 1U},
        {64U, 4U},
        {64U, 16U},
        {64U, 64U},
    }};
    for (const BoundaryKind boundary : kBookExchange) {
        for (const Side side : kSides) {
            for (const auto& [f, l] : kSweepPairs) {
                for (const bool is_residual : {false, true}) {
                    const std::string_view variant = is_residual ? "residual" : "exact";
                    const std::string params = "F=" + std::to_string(f) + "_L=" + std::to_string(l);
                    CellSpec spec;
                    spec.kind = CellKind::q2_sweep;
                    spec.incoming_side = side;
                    spec.sub_variant = std::string(variant);
                    spec.sweep_f = f;
                    spec.sweep_l = l;
                    spec.residual = is_residual;
                    spec.meta.group = "q2_sweep_grid";
                    spec.meta.boundary = boundary;
                    spec.meta.variant = std::string(variant);
                    spec.meta.side = std::string(side_name(side));
                    spec.meta.params = params;
                    spec.meta.cell_id =
                        make_cell_id("q2_sweep_grid", boundary, variant, side_name(side), params);
                    spec.meta.pair_key = "q2_sweep_grid__" + std::string(boundary_name(boundary)) +
                                         "__" + std::string(side_name(side)) + "__" + params;
                    spec.meta.planned_mode = MeasurementMode::single_op;
                    spec.meta.price_levels = 128U;
                    spec.meta.total_orders = 1024U;
                    spec.meta.fills_param = f;
                    spec.meta.levels_param = l;
                    spec.meta.private_capacity_status =
                        boundary == BoundaryKind::exchange ? "unknown" : "n/a";
                    catalog.push_back(std::move(spec));
                }
            }
        }
    }

    // Group 5: q3_buffers (12 cells).
    for (const Side side : kSides) {
        for (const std::uint32_t prior_h : {0U, 64U}) {
            const std::string_view variant = prior_h == 0U ? "prior_h0" : "prior_h64";
            const std::string params = "F=1_L=1_P=64_N=512";
            CellSpec spec;
            spec.kind = CellKind::q3_prior_h;
            spec.incoming_side = side;
            spec.sub_variant = std::string(variant);
            spec.sweep_f = 1U;
            spec.sweep_l = 1U;
            spec.meta.group = "q3_buffers";
            spec.meta.boundary = BoundaryKind::book;
            spec.meta.variant = std::string(variant);
            spec.meta.side = std::string(side_name(side));
            spec.meta.params = params;
            spec.meta.cell_id =
                make_cell_id("q3_buffers", BoundaryKind::book, variant, side_name(side), params);
            spec.meta.pair_key = "q3_buffers__prior__" + std::string(side_name(side));
            spec.meta.planned_mode = MeasurementMode::single_op;
            spec.meta.price_levels = 64U;
            spec.meta.total_orders = 512U;
            spec.meta.fills_param = 1U;
            spec.meta.levels_param = 1U;
            spec.meta.prior_history_len = prior_h;
            spec.meta.private_capacity_status = "observable_match_result_capacity=64";
            catalog.push_back(std::move(spec));
        }
    }
    for (const BoundaryKind boundary : kBookExchange) {
        for (const Side side : kSides) {
            for (const bool growing : {true, false}) {
                const std::string_view variant = growing ? "growing" : "warmed";
                const std::string params = "F=64_L=16_P=128_N=1024";
                CellSpec spec;
                spec.kind = CellKind::q3_grow_warm;
                spec.incoming_side = side;
                spec.sub_variant = std::string(variant);
                spec.sweep_f = 64U;
                spec.sweep_l = 16U;
                spec.is_growing = growing;
                spec.meta.group = "q3_buffers";
                spec.meta.boundary = boundary;
                spec.meta.variant = std::string(variant);
                spec.meta.side = std::string(side_name(side));
                spec.meta.params = params;
                spec.meta.cell_id =
                    make_cell_id("q3_buffers", boundary, variant, side_name(side), params);
                spec.meta.pair_key = "q3_buffers__grow_warm__" +
                                     std::string(boundary_name(boundary)) + "__" +
                                     std::string(side_name(side));
                spec.meta.planned_mode = MeasurementMode::single_op;
                spec.meta.price_levels = 128U;
                spec.meta.total_orders = 1024U;
                spec.meta.fills_param = 64U;
                spec.meta.levels_param = 16U;
                spec.meta.private_capacity_status =
                    boundary == BoundaryKind::exchange ? "unknown" : "observable_match_result";
                if (growing) {
                    spec.meta.notes.push_back(
                        "Fresh unprimed instance per sample; no warmup reuse of timed object");
                }
                catalog.push_back(std::move(spec));
            }
        }
    }

    // Group 6: q4_routing (12 cells).
    constexpr std::array<std::uint32_t, 3> kRemoteSizes{0U, 1024U, 65536U};
    for (const std::string_view variant : {"routing_partial_hit", "routing_sweep_residual"}) {
        for (const Side side : kSides) {
            for (const std::uint32_t remote : kRemoteSizes) {
                const std::string params = "P=64_N=512_remote=" + std::to_string(remote);
                CellSpec spec;
                spec.kind = CellKind::q4_routing;
                spec.incoming_side = side;
                spec.sub_variant = std::string(variant);
                spec.residual = (variant == "routing_sweep_residual");
                spec.sweep_f = spec.residual ? 16U : 1U;
                spec.sweep_l = spec.residual ? 4U : 1U;
                spec.meta.group = "q4_routing";
                spec.meta.boundary = BoundaryKind::exchange;
                spec.meta.variant = std::string(variant);
                spec.meta.side = std::string(side_name(side));
                spec.meta.params = params;
                spec.meta.cell_id = make_cell_id("q4_routing", BoundaryKind::exchange, variant,
                                                 side_name(side), params);
                spec.meta.pair_key =
                    "q4_routing__" + std::string(variant) + "__" + std::string(side_name(side));
                spec.meta.planned_mode = MeasurementMode::single_op;
                spec.meta.price_levels = 64U;
                spec.meta.total_orders = 512U;
                spec.meta.fills_param = spec.sweep_f;
                spec.meta.levels_param = spec.sweep_l;
                spec.meta.remote_orders = remote;
                spec.meta.private_capacity_status = "unknown";
                spec.meta.notes.push_back(
                    "Confounder: remote orders increase resident memory and CPU cache footprint in "
                    "addition to hash table load");
                if (variant == "routing_partial_hit") {
                    spec.meta.notes.push_back("front_qty=" +
                                              std::to_string(kRoutingPartialFrontQty));
                }
                catalog.push_back(std::move(spec));
            }
        }
    }

    // Group 7: q5_observation (28 cells).
    constexpr std::array<std::uint32_t, 3> kObsOrdersPerPrice{1U, 8U, 64U};
    for (const std::string_view prefix : {"book_snapshot", "exchange_snapshot"}) {
        for (const Side side : kSides) {
            for (const std::uint32_t opp : kObsOrdersPerPrice) {
                const std::uint32_t n = 64U * opp;
                for (const bool is_destroy : {false, true}) {
                    const std::string variant =
                        std::string(prefix) + (is_destroy ? "_destroy" : "_create");
                    const std::string params = "P=64_N=" + std::to_string(n);
                    CellSpec spec;
                    spec.kind = CellKind::q5_snapshot;
                    spec.incoming_side = side;
                    spec.sub_variant = variant;
                    spec.orders_per_price = opp;
                    spec.is_destroy = is_destroy;
                    spec.meta.group = "q5_observation";
                    spec.meta.boundary = BoundaryKind::observation;
                    spec.meta.variant = variant;
                    spec.meta.side = std::string(side_name(side));
                    spec.meta.params = params;
                    spec.meta.cell_id = make_cell_id("q5_observation", BoundaryKind::observation,
                                                     variant, side_name(side), params);
                    spec.meta.pair_key = "q5_observation__" + std::string(prefix) + "__" +
                                         std::string(side_name(side)) + "__N=" + std::to_string(n);
                    spec.meta.planned_mode = MeasurementMode::single_op;
                    spec.meta.price_levels = 64U;
                    spec.meta.total_orders = n;
                    spec.meta.payload_bytes = static_cast<std::uint64_t>(n) * sizeof(Order);
                    spec.meta.private_capacity_status =
                        prefix == "exchange_snapshot" ? "unknown" : "n/a";
                    catalog.push_back(std::move(spec));
                }
            }
        }
    }
    struct ClearVariant {
        std::string_view params;
        std::uint32_t f;
        std::uint32_t l;
        bool sustained;
    };
    constexpr std::array<ClearVariant, 4> kClearVariants{{
        {"F=1_L=1", 1U, 1U, false},
        {"F=16_L=16", 16U, 16U, false},
        {"F=64_L=16", 64U, 16U, false},
        {"cycle=sustained", 0U, 0U, true},
    }};
    for (const ClearVariant& cv : kClearVariants) {
        CellSpec spec;
        spec.kind = CellKind::q5_recorder_clear;
        spec.sub_variant = "recorder_clear";
        spec.clear_f = cv.f;
        spec.clear_l = cv.l;
        spec.clear_sustained = cv.sustained;
        spec.meta.group = "q5_observation";
        spec.meta.boundary = BoundaryKind::observation;
        spec.meta.variant = "recorder_clear";
        spec.meta.side = "both";
        spec.meta.params = std::string(cv.params);
        spec.meta.cell_id = make_cell_id("q5_observation", BoundaryKind::observation,
                                         "recorder_clear", "both", cv.params);
        spec.meta.pair_key = "q5_observation__recorder_clear";
        spec.meta.planned_mode = MeasurementMode::batched_mean;
        spec.meta.private_capacity_status = "unknown";
        spec.meta.notes.push_back(
            "Multi-instance batch touches more cache lines than a single hot instance");
        catalog.push_back(std::move(spec));
    }

    // Group 8: ctrl_rejections (6 cells).
    for (const Side side : kSides) {
        for (const std::string_view variant :
             {"reject_zero_quantity", "reject_unknown_instrument", "reject_zero_on_unknown"}) {
            const std::string params = "P=64_N=512";
            CellSpec spec;
            spec.kind = CellKind::ctrl_rejection;
            spec.incoming_side = side;
            spec.sub_variant = std::string(variant);
            spec.meta.group = "ctrl_rejections";
            spec.meta.boundary = BoundaryKind::exchange;
            spec.meta.variant = std::string(variant);
            spec.meta.side = std::string(side_name(side));
            spec.meta.params = params;
            spec.meta.cell_id = make_cell_id("ctrl_rejections", BoundaryKind::exchange, variant,
                                             side_name(side), params);
            spec.meta.pair_key = "ctrl_rejections__" + std::string(side_name(side));
            spec.meta.planned_mode = MeasurementMode::batched_mean;
            spec.meta.price_levels = 64U;
            spec.meta.total_orders = 512U;
            spec.meta.private_capacity_status = "unknown";
            spec.meta.notes.push_back("Sink cleared outside timer between samples");
            catalog.push_back(std::move(spec));
        }
    }

    // Group 9: sustained_throughput (1 cell).
    {
        CellSpec spec;
        spec.kind = CellKind::sustained_cycle;
        spec.sub_variant = "balanced_cycle";
        spec.meta.group = "sustained_throughput";
        spec.meta.boundary = BoundaryKind::sustained;
        spec.meta.variant = "balanced_cycle";
        spec.meta.side = "both";
        spec.meta.params = "subs=66_execs=64";
        spec.meta.cell_id = make_cell_id("sustained_throughput", BoundaryKind::sustained,
                                         "balanced_cycle", "both", "subs=66_execs=64");
        spec.meta.pair_key = "sustained_throughput";
        spec.meta.planned_mode = MeasurementMode::sustained;
        spec.meta.fills_param = 64U;
        spec.meta.levels_param = 8U;
        spec.meta.private_capacity_status = "unknown";
        catalog.push_back(std::move(spec));
    }

    if (catalog.size() != kExpectedCellCount) {
        fail_stop();
    }
    return catalog;
}

struct CellFixture {
    std::vector<SeedOrderSpec> local_seed;
    std::vector<SeedOrderSpec> remote_seed;
    std::vector<MeasuredCommandSpec> commands;
    std::optional<Price> query_price{};
    Side ladder_side{Side::sell};
    std::uint64_t fixture_digest{0};
};

[[nodiscard]] inline std::vector<SeedOrderSpec>
build_sweep_seed(Side incoming_side, std::uint32_t total_levels, std::uint32_t total_orders,
                 std::uint32_t sweep_f, std::uint32_t sweep_l)
{
    std::vector<SeedOrderSpec> orders;
    orders.reserve(total_orders);
    const Side resting_side = opposite_side(incoming_side);
    const std::int64_t start_tick =
        incoming_side == Side::buy ? kBasePriceTick : kBasePriceTick - 1;
    const std::int64_t step = incoming_side == Side::buy ? 1 : -1;

    const std::uint32_t best_per_level = sweep_f / sweep_l;
    const std::uint32_t remaining_levels = total_levels - sweep_l;
    const std::uint32_t remaining_orders = total_orders - sweep_f;
    const std::uint32_t worse_base =
        remaining_levels > 0U ? remaining_orders / remaining_levels : 0U;
    const std::uint32_t worse_rem =
        remaining_levels > 0U ? remaining_orders % remaining_levels : 0U;

    std::size_t idx = 0;
    for (std::uint32_t level = 0; level < total_levels; ++level) {
        std::uint32_t count = best_per_level;
        if (level >= sweep_l) {
            const std::uint32_t worse_idx = level - sweep_l;
            count = worse_base + (worse_idx < worse_rem ? 1U : 0U);
        }
        const Price price = Price::fromWhole(start_tick + step * static_cast<std::int64_t>(level));
        for (std::uint32_t j = 0; j < count; ++j) {
            orders.push_back(SeedOrderSpec{
                .instrument_id = kLocalInstrument,
                .side = resting_side,
                .price = price,
                .quantity = must_positive(1U),
                .participant_id = maker_participant(idx++),
            });
        }
    }
    return orders;
}

[[nodiscard]] inline std::vector<SeedOrderSpec>
build_uniform_opposite_seed(Side incoming_side, std::uint32_t total_levels,
                            std::uint32_t orders_per_level)
{
    std::vector<SeedOrderSpec> orders;
    orders.reserve(static_cast<std::size_t>(total_levels) * orders_per_level);
    const Side resting_side = opposite_side(incoming_side);
    const std::int64_t start_tick =
        incoming_side == Side::buy ? kBasePriceTick : kBasePriceTick - 1;
    const std::int64_t step = incoming_side == Side::buy ? 1 : -1;

    std::size_t idx = 0;
    for (std::uint32_t level = 0; level < total_levels; ++level) {
        const Price price = Price::fromWhole(start_tick + step * static_cast<std::int64_t>(level));
        for (std::uint32_t j = 0; j < orders_per_level; ++j) {
            orders.push_back(SeedOrderSpec{
                .instrument_id = kLocalInstrument,
                .side = resting_side,
                .price = price,
                .quantity = must_positive(1U),
                .participant_id = maker_participant(idx++),
            });
        }
    }
    return orders;
}

[[nodiscard]] inline std::vector<MeasuredCommandSpec> build_sustained_cycle_commands()
{
    std::vector<MeasuredCommandSpec> cmds;
    cmds.reserve(66U);

    // First half: rest 32 unit sells at 1000..1003, sweep with buy 32 at 1003.
    std::size_t maker_idx = 0;
    for (std::int64_t level = 0; level < 4; ++level) {
        const Price price = Price::fromWhole(kBasePriceTick + level);
        for (std::uint32_t j = 0; j < 8U; ++j) {
            cmds.push_back(MeasuredCommandSpec{
                .instrument_id = kLocalInstrument,
                .side = Side::sell,
                .price = price,
                .quantity = Quantity{1U},
                .participant_id = maker_participant(maker_idx++),
            });
        }
    }
    cmds.push_back(MeasuredCommandSpec{
        .instrument_id = kLocalInstrument,
        .side = Side::buy,
        .price = Price::fromWhole(kBasePriceTick + 3),
        .quantity = Quantity{32U},
        .participant_id = taker_participant(0U),
    });

    // Second half: rest 32 unit buys at 999..996, sweep with sell 32 at 996.
    for (std::int64_t level = 0; level < 4; ++level) {
        const Price price = Price::fromWhole(kBasePriceTick - 1 - level);
        for (std::uint32_t j = 0; j < 8U; ++j) {
            cmds.push_back(MeasuredCommandSpec{
                .instrument_id = kLocalInstrument,
                .side = Side::buy,
                .price = price,
                .quantity = Quantity{1U},
                .participant_id = maker_participant(maker_idx++),
            });
        }
    }
    cmds.push_back(MeasuredCommandSpec{
        .instrument_id = kLocalInstrument,
        .side = Side::sell,
        .price = Price::fromWhole(kBasePriceTick - 4),
        .quantity = Quantity{32U},
        .participant_id = taker_participant(1U),
    });
    return cmds;
}

[[nodiscard]] inline CellFixture build_fixture(const CellSpec& spec, std::uint64_t seed)
{
    CellFixture fx;
    const Side side = spec.incoming_side;
    const std::int64_t bid_start = kBasePriceTick - 1;
    const std::int64_t ask_start = kBasePriceTick;

    switch (spec.kind) {
    case CellKind::q1_insert: {
        const std::uint32_t p = spec.meta.price_levels;
        const std::uint32_t per_level = spec.meta.total_orders / p;
        fx.ladder_side = side;
        std::size_t idx = 0;
        for (std::uint32_t i = 0; i < p; ++i) {
            const Price price = side == Side::buy
                                    ? Price::fromWhole(bid_start - static_cast<std::int64_t>(i))
                                    : Price::fromWhole(ask_start + static_cast<std::int64_t>(i));
            for (std::uint32_t j = 0; j < per_level; ++j) {
                fx.local_seed.push_back(SeedOrderSpec{
                    .instrument_id = kLocalInstrument,
                    .side = side,
                    .price = price,
                    .quantity = must_positive(1U),
                    .participant_id = maker_participant(idx++),
                });
            }
        }
        const Price incoming_price =
            spec.sub_variant == "insert_existing_level"
                ? Price::fromWhole(side == Side::buy ? bid_start : ask_start)
                : Price::fromWhole(side == Side::buy ? ask_start : bid_start);
        fx.commands.push_back(MeasuredCommandSpec{
            .instrument_id = kLocalInstrument,
            .side = side,
            .price = incoming_price,
            .quantity = Quantity{1U},
            .participant_id = taker_participant(0U),
        });
        break;
    }
    case CellKind::q1_match_state: {
        const std::uint32_t p = spec.meta.price_levels;
        const Side rest_side = opposite_side(side);
        fx.ladder_side = rest_side;
        const std::int64_t start_tick = side == Side::buy ? ask_start : bid_start;
        const std::int64_t step = side == Side::buy ? 1 : -1;
        std::size_t idx = 0;
        if (spec.sub_variant == "match_last_order_removed") {
            fx.local_seed.push_back(SeedOrderSpec{
                .instrument_id = kLocalInstrument,
                .side = rest_side,
                .price = Price::fromWhole(start_tick),
                .quantity = must_positive(1U),
                .participant_id = maker_participant(idx++),
            });
            if (p > 1U) {
                const std::uint32_t base = 511U / (p - 1U);
                const std::uint32_t rem = 511U % (p - 1U);
                for (std::uint32_t i = 1U; i < p; ++i) {
                    const std::uint32_t count = base + ((i - 1U) < rem ? 1U : 0U);
                    const Price price =
                        Price::fromWhole(start_tick + step * static_cast<std::int64_t>(i));
                    for (std::uint32_t j = 0; j < count; ++j) {
                        fx.local_seed.push_back(SeedOrderSpec{
                            .instrument_id = kLocalInstrument,
                            .side = rest_side,
                            .price = price,
                            .quantity = must_positive(1U),
                            .participant_id = maker_participant(idx++),
                        });
                    }
                }
            }
        } else {
            const std::uint32_t per_level = 512U / p;
            for (std::uint32_t i = 0; i < p; ++i) {
                const Price price =
                    Price::fromWhole(start_tick + step * static_cast<std::int64_t>(i));
                for (std::uint32_t j = 0; j < per_level; ++j) {
                    const std::uint32_t qty =
                        (spec.sub_variant == "match_partial" && i == 0U && j == 0U)
                            ? kPartialFillFrontQty
                            : 1U;
                    fx.local_seed.push_back(SeedOrderSpec{
                        .instrument_id = kLocalInstrument,
                        .side = rest_side,
                        .price = price,
                        .quantity = must_positive(qty),
                        .participant_id = maker_participant(idx++),
                    });
                }
            }
        }
        fx.commands.push_back(MeasuredCommandSpec{
            .instrument_id = kLocalInstrument,
            .side = side,
            .price = Price::fromWhole(start_tick),
            .quantity = Quantity{1U},
            .participant_id = taker_participant(0U),
        });
        break;
    }
    case CellKind::q6_ladder_read: {
        fx.ladder_side = Side::sell;
        const std::uint32_t p = spec.meta.price_levels;
        if (p == 0U) {
            if (spec.sub_variant == "depth_at_empty_miss") {
                fx.query_price = Price::fromWhole(kBasePriceTick);
            }
        } else {
            const std::uint32_t per_level = 512U / p;
            const bool is_miss = spec.sub_variant == "depth_at_miss";
            const std::int64_t spacing = is_miss ? 2 : 1;
            std::size_t idx = 0;
            for (std::uint32_t i = 0; i < p; ++i) {
                const Price price =
                    Price::fromWhole(kBasePriceTick + spacing * static_cast<std::int64_t>(i));
                for (std::uint32_t j = 0; j < per_level; ++j) {
                    fx.local_seed.push_back(SeedOrderSpec{
                        .instrument_id = kLocalInstrument,
                        .side = Side::sell,
                        .price = price,
                        .quantity = must_positive(1U),
                        .participant_id = maker_participant(idx++),
                    });
                }
            }
            if (spec.sub_variant == "depth_at_hit") {
                fx.query_price =
                    Price::fromWhole(kBasePriceTick + static_cast<std::int64_t>(p / 2U));
            } else if (is_miss) {
                if (p == 1U) {
                    // Explicit contract rule: no interior exists for P=1, so query adjacent 1001.
                    fx.query_price = Price::fromWhole(kBasePriceTick + 1);
                } else {
                    fx.query_price = Price::fromWhole(kBasePriceTick +
                                                      2 * static_cast<std::int64_t>(p / 2U) - 1);
                }
            }
        }
        break;
    }
    case CellKind::q2_sweep:
    case CellKind::q3_grow_warm: {
        fx.local_seed = build_sweep_seed(side, 128U, 1024U, spec.sweep_f, spec.sweep_l);
        const std::int64_t start_tick = side == Side::buy ? ask_start : bid_start;
        const std::int64_t step = side == Side::buy ? 1 : -1;
        const Price incoming_price =
            Price::fromWhole(start_tick + step * static_cast<std::int64_t>(spec.sweep_l - 1U));
        fx.commands.push_back(MeasuredCommandSpec{
            .instrument_id = kLocalInstrument,
            .side = side,
            .price = incoming_price,
            .quantity = Quantity{spec.sweep_f + (spec.residual ? 1U : 0U)},
            .participant_id = taker_participant(0U),
        });
        break;
    }
    case CellKind::q3_prior_h: {
        fx.local_seed = build_uniform_opposite_seed(side, 64U, 8U);
        const Price incoming_price = Price::fromWhole(side == Side::buy ? ask_start : bid_start);
        fx.commands.push_back(MeasuredCommandSpec{
            .instrument_id = kLocalInstrument,
            .side = side,
            .price = incoming_price,
            .quantity = Quantity{1U},
            .participant_id = taker_participant(0U),
        });
        break;
    }
    case CellKind::q4_routing: {
        if (spec.sub_variant == "routing_partial_hit") {
            fx.local_seed = build_uniform_opposite_seed(side, 64U, 8U);
            fx.local_seed[0].quantity = must_positive(kRoutingPartialFrontQty);
            const Price incoming_price =
                Price::fromWhole(side == Side::buy ? ask_start : bid_start);
            fx.commands.push_back(MeasuredCommandSpec{
                .instrument_id = kLocalInstrument,
                .side = side,
                .price = incoming_price,
                .quantity = Quantity{1U},
                .participant_id = taker_participant(0U),
            });
        } else {
            fx.local_seed = build_sweep_seed(side, 64U, 512U, 16U, 4U);
            const std::int64_t start_tick = side == Side::buy ? ask_start : bid_start;
            const std::int64_t step = side == Side::buy ? 1 : -1;
            const Price incoming_price = Price::fromWhole(start_tick + step * 3);
            fx.commands.push_back(MeasuredCommandSpec{
                .instrument_id = kLocalInstrument,
                .side = side,
                .price = incoming_price,
                .quantity = Quantity{17U},
                .participant_id = taker_participant(0U),
            });
        }
        fx.remote_seed.reserve(spec.meta.remote_orders);
        for (std::uint32_t k = 0; k < spec.meta.remote_orders; ++k) {
            fx.remote_seed.push_back(SeedOrderSpec{
                .instrument_id = kRemoteInstrument,
                .side = Side::sell,
                .price = Price::fromWhole(2000 + static_cast<std::int64_t>(k % 256U)),
                .quantity = must_positive(1U),
                .participant_id = maker_participant(k),
            });
        }
        break;
    }
    case CellKind::q5_snapshot: {
        std::size_t idx = 0;
        for (std::uint32_t i = 0; i < 64U; ++i) {
            const Price price = side == Side::buy
                                    ? Price::fromWhole(bid_start - static_cast<std::int64_t>(i))
                                    : Price::fromWhole(ask_start + static_cast<std::int64_t>(i));
            for (std::uint32_t j = 0; j < spec.orders_per_price; ++j) {
                fx.local_seed.push_back(SeedOrderSpec{
                    .instrument_id = kLocalInstrument,
                    .side = side,
                    .price = price,
                    .quantity = must_positive(1U),
                    .participant_id = maker_participant(idx++),
                });
            }
        }
        break;
    }
    case CellKind::q5_recorder_clear: {
        if (spec.clear_sustained) {
            fx.commands = build_sustained_cycle_commands();
        } else {
            if (spec.clear_f == 1U && spec.clear_l == 1U) {
                fx.local_seed = build_uniform_opposite_seed(Side::buy, 64U, 8U);
            } else {
                fx.local_seed =
                    build_sweep_seed(Side::buy, 128U, 1024U, spec.clear_f, spec.clear_l);
            }
            fx.commands.push_back(MeasuredCommandSpec{
                .instrument_id = kLocalInstrument,
                .side = Side::buy,
                .price = Price::fromWhole(ask_start + static_cast<std::int64_t>(spec.clear_l - 1U)),
                .quantity = Quantity{spec.clear_f},
                .participant_id = taker_participant(0U),
            });
        }
        break;
    }
    case CellKind::ctrl_rejection: {
        fx.local_seed = build_uniform_opposite_seed(side, 64U, 8U);
        InstrumentId target = kLocalInstrument;
        Quantity qty{0U};
        if (spec.sub_variant == "reject_zero_quantity") {
            target = kLocalInstrument;
            qty = Quantity{0U};
        } else if (spec.sub_variant == "reject_unknown_instrument") {
            target = kUnknownInstrument;
            qty = Quantity{1U};
        } else {
            target = kUnknownInstrument;
            qty = Quantity{0U};
        }
        fx.commands.push_back(MeasuredCommandSpec{
            .instrument_id = target,
            .side = side,
            .price = Price::fromWhole(side == Side::buy ? ask_start : bid_start),
            .quantity = qty,
            .participant_id = taker_participant(0U),
        });
        break;
    }
    case CellKind::sustained_cycle: {
        fx.commands = build_sustained_cycle_commands();
        break;
    }
    }

    std::vector<SeedOrderSpec> all_seed = fx.local_seed;
    all_seed.insert(all_seed.end(), fx.remote_seed.begin(), fx.remote_seed.end());
    fx.fixture_digest = digest_fixture(spec.meta.cell_id, seed, all_seed, fx.commands);
    return fx;
}

inline void seed_ladder(PriceLadder& ladder, const std::vector<SeedOrderSpec>& orders,
                        std::uint64_t id_start = 0ULL)
{
    std::uint64_t next_id = id_start;
    for (const SeedOrderSpec& s : orders) {
        ladder.addRestingOrder(Order{
            .id = OrderId{next_id++},
            .price = s.price,
            .quantity = s.quantity,
            .side = s.side,
        });
    }
}

inline void seed_oracle_ladder(OracleLadder& ladder, const std::vector<SeedOrderSpec>& orders,
                               std::uint64_t id_start = 0ULL)
{
    std::uint64_t next_id = id_start;
    for (const SeedOrderSpec& s : orders) {
        ladder.addRestingOrder(Order{
            .id = OrderId{next_id++},
            .price = s.price,
            .quantity = s.quantity,
            .side = s.side,
        });
    }
}

inline void seed_book(OrderBook& book, const std::vector<SeedOrderSpec>& orders,
                      MatchResult& scratch, std::uint64_t id_start = 0ULL)
{
    std::uint64_t next_id = id_start;
    for (const SeedOrderSpec& s : orders) {
        book.newOrder(
            Order{
                .id = OrderId{next_id++},
                .price = s.price,
                .quantity = s.quantity,
                .side = s.side,
            },
            scratch);
    }
}

inline void seed_oracle_book(OracleBook& book, const std::vector<SeedOrderSpec>& orders,
                             std::uint64_t id_start = 0ULL)
{
    std::uint64_t next_id = id_start;
    for (const SeedOrderSpec& s : orders) {
        const auto res = book.newOrder(Order{
            .id = OrderId{next_id++},
            .price = s.price,
            .quantity = s.quantity,
            .side = s.side,
        });
        if (!res.executions.empty()) {
            fail_stop();
        }
    }
}

inline void seed_exchange(Exchange& exchange, RecordingEventSink& sink,
                          const std::vector<SeedOrderSpec>& orders)
{
    for (const SeedOrderSpec& s : orders) {
        const auto res = exchange.newOrder(s.participant_id, NewOrderRequest{
                                                                 .instrument_id = s.instrument_id,
                                                                 .side = s.side,
                                                                 .price = s.price,
                                                                 .quantity = Quantity{s.quantity},
                                                             });
        if (!res.has_value()) {
            fail_stop();
        }
    }
    sink.clear();
}

inline void seed_oracle_exchange(OracleExchange& oracle, const std::vector<SeedOrderSpec>& orders)
{
    for (const SeedOrderSpec& s : orders) {
        const auto res = oracle.newOrder(s.participant_id, s.instrument_id, s.side, s.price,
                                         Quantity{s.quantity});
        if (!res.accepted) {
            fail_stop();
        }
    }
    oracle.clearEvents();
}

inline void populate_prior_executions(ExecutionList& executions, std::uint32_t count)
{
    executions.clear();
    for (std::uint32_t i = 0; i < count; ++i) {
        executions.push_back(Execution{
            .price = Price::fromWhole(kBasePriceTick + static_cast<std::int64_t>(i)),
            .match =
                MatchExecution{
                    .resting_order_id = OrderId{900'000ULL + i},
                    .executed_quantity = must_positive(1U),
                    .resting_remaining_quantity = Quantity{0U},
                },
        });
    }
}

[[nodiscard]] inline std::vector<std::pair<std::int64_t, std::uint64_t>>
collect_affected_depths(const OracleSnapshot& snap, Side incoming_side, Price incoming_price,
                        const std::vector<OracleExecution>& executions,
                        std::uint32_t incoming_remaining)
{
    std::vector<std::pair<std::int64_t, std::uint64_t>> out;
    const Side opp = opposite_side(incoming_side);
    std::optional<Price> last_price;
    for (const OracleExecution& exec : executions) {
        if (!last_price.has_value() || exec.price != *last_price) {
            last_price = exec.price;
            out.emplace_back(exec.price.raw(), depth_from_snapshot(snap, opp, exec.price));
        }
    }
    if (incoming_remaining > 0U) {
        out.emplace_back(incoming_price.raw(),
                         depth_from_snapshot(snap, incoming_side, incoming_price));
    }
    return out;
}

[[nodiscard]] inline std::vector<OracleExecution> to_oracle_executions(const ExecutionList& execs)
{
    std::vector<OracleExecution> out;
    out.reserve(execs.size());
    for (const Execution& ex : execs) {
        out.push_back(OracleExecution{
            .price = ex.price,
            .resting_order_id = ex.match.resting_order_id,
            .executed_quantity = ex.match.executed_quantity,
            .resting_remaining_quantity = ex.match.resting_remaining_quantity,
        });
    }
    return out;
}

[[nodiscard]] inline WorkCounts
execute_sustained_cycle(Exchange& exchange, RecordingEventSink& sink,
                        const std::vector<MeasuredCommandSpec>& cmds, std::uint64_t& digest_out)
{
    WorkCounts counts;
    Fnv1a64 cycle_hash;
    for (const MeasuredCommandSpec& cmd : cmds) {
        const auto res =
            exchange.newOrder(cmd.participant_id, NewOrderRequest{
                                                      .instrument_id = cmd.instrument_id,
                                                      .side = cmd.side,
                                                      .price = cmd.price,
                                                      .quantity = cmd.quantity,
                                                  });
        counts.submissions += 1U;
        if (res.has_value()) {
            counts.ids_consumed += 1U;
            cycle_hash.updateU64(res->value());
        } else {
            fail_stop();
        }
    }
    const SinkEventSummary summary = summarize_sink(sink);
    counts.fills = summary.fills;
    counts.trades = summary.trades;
    counts.depth_updates = summary.depth_updates;
    counts.rejections = summary.rejections;
    counts.private_events = summary.private_events;
    counts.public_events = summary.public_events;
    counts.executions = summary.trades;
    sink.clear();
    cycle_hash.updateU64(counts.executions);
    cycle_hash.updateU64(counts.fills);
    cycle_hash.updateU64(counts.trades);
    cycle_hash.updateU64(counts.depth_updates);
    digest_out = cycle_hash.value();
    return counts;
}

[[nodiscard]] inline WorkCounts
execute_oracle_sustained_cycle(OracleExchange& oracle, const std::vector<MeasuredCommandSpec>& cmds,
                               std::uint64_t& digest_out)
{
    WorkCounts counts;
    Fnv1a64 cycle_hash;
    for (const MeasuredCommandSpec& cmd : cmds) {
        const auto out = oracle.newOrder(cmd.participant_id, cmd.instrument_id, cmd.side, cmd.price,
                                         cmd.quantity);
        counts.submissions += out.counts.submissions;
        counts.executions += out.counts.executions;
        counts.fills += out.counts.fills;
        counts.trades += out.counts.trades;
        counts.depth_updates += out.counts.depth_updates;
        counts.rejections += out.counts.rejections;
        counts.private_events += out.counts.private_events;
        counts.public_events += out.counts.public_events;
        counts.ids_consumed += out.counts.ids_consumed;
        if (out.accepted) {
            cycle_hash.updateU64(out.order_id.value());
        } else {
            fail_stop();
        }
    }
    oracle.clearEvents();
    cycle_hash.updateU64(counts.executions);
    cycle_hash.updateU64(counts.fills);
    cycle_hash.updateU64(counts.trades);
    cycle_hash.updateU64(counts.depth_updates);
    digest_out = cycle_hash.value();
    return counts;
}

inline void reset_sweep_in_place_book(OrderBook& book, const CellSpec& spec, const CellFixture& fx,
                                      MatchResult& scratch, std::uint64_t& next_order_id)
{
    const Side incoming_side = spec.incoming_side;
    const Side rest_side = opposite_side(incoming_side);
    const std::int64_t start_tick =
        incoming_side == Side::buy ? kBasePriceTick : kBasePriceTick - 1;
    const std::int64_t step = incoming_side == Side::buy ? 1 : -1;

    if (spec.residual) {
        const Price res_price = fx.commands[0].price;
        book.newOrder(
            Order{
                .id = OrderId{next_order_id++},
                .price = res_price,
                .quantity = must_positive(1U),
                .side = rest_side,
            },
            scratch);
    }

    const std::uint32_t per_level = spec.sweep_f / spec.sweep_l;
    for (std::uint32_t level = 0; level < spec.sweep_l; ++level) {
        const Price price = Price::fromWhole(start_tick + step * static_cast<std::int64_t>(level));
        for (std::uint32_t j = 0; j < per_level; ++j) {
            book.newOrder(
                Order{
                    .id = OrderId{next_order_id++},
                    .price = price,
                    .quantity = must_positive(1U),
                    .side = rest_side,
                },
                scratch);
        }
    }
}

inline void reset_sweep_in_place_exchange(Exchange& exchange, RecordingEventSink& sink,
                                          const CellSpec& spec, const CellFixture& fx)
{
    const Side incoming_side = spec.incoming_side;
    const Side rest_side = opposite_side(incoming_side);
    const std::int64_t start_tick =
        incoming_side == Side::buy ? kBasePriceTick : kBasePriceTick - 1;
    const std::int64_t step = incoming_side == Side::buy ? 1 : -1;

    if (spec.residual) {
        const auto res =
            exchange.newOrder(taker_participant(1U), NewOrderRequest{
                                                         .instrument_id = kLocalInstrument,
                                                         .side = rest_side,
                                                         .price = fx.commands[0].price,
                                                         .quantity = Quantity{1U},
                                                     });
        if (!res.has_value()) {
            fail_stop();
        }
    }

    const std::uint32_t per_level = spec.sweep_f / spec.sweep_l;
    std::size_t maker_idx = 0;
    for (std::uint32_t level = 0; level < spec.sweep_l; ++level) {
        const Price price = Price::fromWhole(start_tick + step * static_cast<std::int64_t>(level));
        for (std::uint32_t j = 0; j < per_level; ++j) {
            const auto res = exchange.newOrder(maker_participant(maker_idx++),
                                               NewOrderRequest{
                                                   .instrument_id = kLocalInstrument,
                                                   .side = rest_side,
                                                   .price = price,
                                                   .quantity = Quantity{1U},
                                               });
            if (!res.has_value()) {
                fail_stop();
            }
        }
    }
    sink.clear();
}

inline void reset_sweep_in_place_oracle_book(OracleBook& oracle, const CellSpec& spec,
                                             const CellFixture& fx, std::uint64_t& next_order_id)
{
    const Side incoming_side = spec.incoming_side;
    const Side rest_side = opposite_side(incoming_side);
    const std::int64_t start_tick =
        incoming_side == Side::buy ? kBasePriceTick : kBasePriceTick - 1;
    const std::int64_t step = incoming_side == Side::buy ? 1 : -1;

    if (spec.residual) {
        const auto r = oracle.newOrder(Order{
            .id = OrderId{next_order_id++},
            .price = fx.commands[0].price,
            .quantity = must_positive(1U),
            .side = rest_side,
        });
        if (r.executions.size() != 1U) {
            fail_stop();
        }
    }

    const std::uint32_t per_level = spec.sweep_f / spec.sweep_l;
    for (std::uint32_t level = 0; level < spec.sweep_l; ++level) {
        const Price price = Price::fromWhole(start_tick + step * static_cast<std::int64_t>(level));
        for (std::uint32_t j = 0; j < per_level; ++j) {
            const auto r = oracle.newOrder(Order{
                .id = OrderId{next_order_id++},
                .price = price,
                .quantity = must_positive(1U),
                .side = rest_side,
            });
            if (!r.executions.empty()) {
                fail_stop();
            }
        }
    }
}

inline void reset_sweep_in_place_oracle_exchange(OracleExchange& oracle, const CellSpec& spec,
                                                 const CellFixture& fx)
{
    const Side incoming_side = spec.incoming_side;
    const Side rest_side = opposite_side(incoming_side);
    const std::int64_t start_tick =
        incoming_side == Side::buy ? kBasePriceTick : kBasePriceTick - 1;
    const std::int64_t step = incoming_side == Side::buy ? 1 : -1;

    if (spec.residual) {
        const auto r = oracle.newOrder(taker_participant(1U), kLocalInstrument, rest_side,
                                       fx.commands[0].price, Quantity{1U});
        if (!r.accepted || r.executions.size() != 1U) {
            fail_stop();
        }
    }

    const std::uint32_t per_level = spec.sweep_f / spec.sweep_l;
    std::size_t maker_idx = 0;
    for (std::uint32_t level = 0; level < spec.sweep_l; ++level) {
        const Price price = Price::fromWhole(start_tick + step * static_cast<std::int64_t>(level));
        for (std::uint32_t j = 0; j < per_level; ++j) {
            const auto r = oracle.newOrder(maker_participant(maker_idx++), kLocalInstrument,
                                           rest_side, price, Quantity{1U});
            if (!r.accepted || !r.executions.empty()) {
                fail_stop();
            }
        }
    }
    oracle.clearEvents();
}

struct ValidationRecord {
    std::string cell_id;
    std::uint64_t fixture_digest{0};
    std::uint64_t work_digest{0};
    std::uint64_t expected_work_digest{0};
    std::uint64_t structural_work_digest{0};
    std::uint64_t expected_structural_work_digest{0};
    std::uint64_t snapshot_digest{0};
    std::uint64_t expected_snapshot_digest{0};
    WorkCounts expected_counts;
    WorkCounts observed_counts;
    IdHistory id_history;
    bool passed{false};
    std::string error;
};

[[nodiscard]] inline ValidationRecord validate_cell(const CellSpec& spec, std::uint64_t seed)
{
    const CellFixture fx = build_fixture(spec, seed);
    ValidationRecord rec;
    rec.cell_id = spec.meta.cell_id;
    rec.fixture_digest = fx.fixture_digest;

    auto fail = [&rec](std::string msg) {
        rec.passed = false;
        rec.error = std::move(msg);
        return rec;
    };

    if (spec.kind == CellKind::q6_ladder_read) {
        PriceLadder ladder;
        OracleLadder oracle;
        seed_ladder(ladder, fx.local_seed);
        seed_oracle_ladder(oracle, fx.local_seed);

        std::optional<Price> sut_price;
        std::optional<Price> ora_price;
        std::optional<AggregateQuantity> sut_depth;
        std::optional<AggregateQuantity> ora_depth;

        if (spec.sub_variant == "lowest_price_empty" ||
            spec.sub_variant == "lowest_price_occupied") {
            sut_price = ladder.lowestPrice();
            ora_price = oracle.lowestPrice();
        } else if (spec.sub_variant == "highest_price_empty" ||
                   spec.sub_variant == "highest_price_occupied") {
            sut_price = ladder.highestPrice();
            ora_price = oracle.highestPrice();
        } else {
            if (!fx.query_price.has_value()) {
                return fail("missing query_price for depth_at read");
            }
            sut_depth = ladder.depthAt(*fx.query_price);
            ora_depth = oracle.depthAt(*fx.query_price);
        }

        rec.expected_work_digest = digest_work_ladder_read(ora_price, ora_depth);
        rec.work_digest = digest_work_ladder_read(sut_price, sut_depth);
        rec.expected_structural_work_digest = rec.expected_work_digest;
        rec.structural_work_digest = rec.work_digest;
        const OracleSnapshot ora_snap = oracle_ladder_to_snapshot(oracle, fx.ladder_side);
        const OracleSnapshot sut_snap = ladder_to_oracle_snapshot(ladder, fx.ladder_side);
        rec.expected_snapshot_digest = digest_snapshot(ora_snap);
        rec.snapshot_digest = digest_snapshot(sut_snap);

        if (const auto err =
                compare_digests("work_digest", rec.expected_work_digest, rec.work_digest)) {
            return fail(*err);
        }
        if (const auto err = compare_snapshots(ora_snap, sut_snap)) {
            return fail(*err);
        }
        rec.passed = true;
        return rec;
    }

    if (spec.kind == CellKind::q1_insert && spec.meta.boundary == BoundaryKind::ladder) {
        PriceLadder ladder;
        OracleLadder oracle;
        seed_ladder(ladder, fx.local_seed);
        seed_oracle_ladder(oracle, fx.local_seed);
        const MeasuredCommandSpec& cmd = fx.commands[0];
        const Order order{
            .id = OrderId{static_cast<std::uint64_t>(fx.local_seed.size())},
            .price = cmd.price,
            .quantity = must_positive(cmd.quantity.value()),
            .side = cmd.side,
        };
        ladder.addRestingOrder(order);
        oracle.addRestingOrder(order);

        const OracleSnapshot ora_snap = oracle_ladder_to_snapshot(oracle, fx.ladder_side);
        const OracleSnapshot sut_snap = ladder_to_oracle_snapshot(ladder, fx.ladder_side);
        rec.expected_snapshot_digest = digest_snapshot(ora_snap);
        rec.snapshot_digest = digest_snapshot(sut_snap);
        rec.expected_counts = WorkCounts{
            .same_side_depth_keys = 1U,
            .submissions = 1U,
            .incoming_remaining = 1U,
        };
        rec.observed_counts = rec.expected_counts;
        rec.expected_work_digest =
            digest_work(true, order.id.value(), 1U, {}, rec.expected_counts,
                        {{cmd.price.raw(), oracle.depthAt(cmd.price).value()}});
        rec.work_digest = digest_work(true, order.id.value(), 1U, {}, rec.observed_counts,
                                      {{cmd.price.raw(), ladder.depthAt(cmd.price).value()}});
        rec.expected_structural_work_digest =
            digest_structural_work(true, 0ULL, 1U, {}, rec.expected_counts,
                                   {{cmd.price.raw(), oracle.depthAt(cmd.price).value()}});
        rec.structural_work_digest =
            digest_structural_work(true, 0ULL, 1U, {}, rec.observed_counts,
                                   {{cmd.price.raw(), ladder.depthAt(cmd.price).value()}});
        rec.id_history.local_seed_count = fx.local_seed.size();
        rec.id_history.first_incoming_id = order.id.value();
        rec.id_history.last_incoming_id = order.id.value();

        if (const auto err = compare_snapshots(ora_snap, sut_snap)) {
            return fail(*err);
        }
        if (const auto err =
                compare_digests("work_digest", rec.expected_work_digest, rec.work_digest)) {
            return fail(*err);
        }
        rec.passed = true;
        return rec;
    }

    if (spec.kind == CellKind::q1_match_state && spec.meta.boundary == BoundaryKind::ladder) {
        PriceLadder ladder;
        OracleLadder oracle;
        seed_ladder(ladder, fx.local_seed);
        seed_oracle_ladder(oracle, fx.local_seed);
        const MeasuredCommandSpec& cmd = fx.commands[0];
        const PositiveQuantity req = must_positive(cmd.quantity.value());

        const Execution sut_exec =
            cmd.side == Side::buy ? ladder.matchLowestOrder(req) : ladder.matchHighestOrder(req);
        const OracleExecution ora_exec =
            cmd.side == Side::buy ? oracle.matchLowest(req) : oracle.matchHighest(req);

        const OracleSnapshot ora_snap = oracle_ladder_to_snapshot(oracle, fx.ladder_side);
        const OracleSnapshot sut_snap = ladder_to_oracle_snapshot(ladder, fx.ladder_side);
        rec.expected_snapshot_digest = digest_snapshot(ora_snap);
        rec.snapshot_digest = digest_snapshot(sut_snap);
        rec.expected_counts = WorkCounts{.executions = 1U, .submissions = 1U};
        rec.observed_counts = rec.expected_counts;
        const std::vector<OracleExecution> ora_list{ora_exec};
        const std::vector<OracleExecution> sut_list{OracleExecution{
            .price = sut_exec.price,
            .resting_order_id = sut_exec.match.resting_order_id,
            .executed_quantity = sut_exec.match.executed_quantity,
            .resting_remaining_quantity = sut_exec.match.resting_remaining_quantity,
        }};
        rec.expected_work_digest =
            digest_work(true, 0ULL, 0U, ora_list, rec.expected_counts,
                        {{ora_exec.price.raw(), oracle.depthAt(ora_exec.price).value()}});
        rec.work_digest =
            digest_work(true, 0ULL, 0U, sut_list, rec.observed_counts,
                        {{sut_exec.price.raw(), ladder.depthAt(sut_exec.price).value()}});
        rec.expected_structural_work_digest = digest_structural_work(
            true, 0ULL, 0U, ora_list, rec.expected_counts,
            {{ora_exec.price.raw(), oracle.depthAt(ora_exec.price).value()}});
        rec.structural_work_digest = digest_structural_work(
            true, 0ULL, 0U, sut_list, rec.observed_counts,
            {{sut_exec.price.raw(), ladder.depthAt(sut_exec.price).value()}});
        rec.id_history.local_seed_count = fx.local_seed.size();

        if (const auto err = compare_snapshots(ora_snap, sut_snap)) {
            return fail(*err);
        }
        if (const auto err =
                compare_digests("work_digest", rec.expected_work_digest, rec.work_digest)) {
            return fail(*err);
        }
        rec.passed = true;
        return rec;
    }

    if (spec.meta.boundary == BoundaryKind::book ||
        (spec.kind == CellKind::q5_snapshot && spec.sub_variant.starts_with("book_snapshot"))) {
        OrderBook book;
        OracleBook oracle;
        MatchResult scratch{
            .incoming_order_id = OrderId{0U},
            .incoming_remaining_quantity = Quantity{0U},
            .executions = {},
        };
        seed_book(book, fx.local_seed, scratch);
        seed_oracle_book(oracle, fx.local_seed);

        if (spec.kind == CellKind::q5_snapshot) {
            const OracleSnapshot ora_snap = oracle.snapshot();
            const OracleSnapshot sut_snap = to_oracle_snapshot(book.snapshot());
            rec.expected_snapshot_digest = digest_snapshot(ora_snap);
            rec.snapshot_digest = digest_snapshot(sut_snap);
            rec.expected_work_digest = rec.expected_snapshot_digest;
            rec.work_digest = rec.snapshot_digest;
            rec.expected_structural_work_digest = rec.expected_snapshot_digest;
            rec.structural_work_digest = rec.snapshot_digest;
            rec.id_history.local_seed_count = fx.local_seed.size();
            if (const auto err = compare_snapshots(ora_snap, sut_snap)) {
                return fail(*err);
            }
            rec.passed = true;
            return rec;
        }

        const MeasuredCommandSpec& cmd = fx.commands[0];
        const Order order{
            .id = OrderId{static_cast<std::uint64_t>(fx.local_seed.size())},
            .price = cmd.price,
            .quantity = must_positive(cmd.quantity.value()),
            .side = cmd.side,
        };
        MatchResult result{
            .incoming_order_id = OrderId{0U},
            .incoming_remaining_quantity = Quantity{0U},
            .executions = {},
        };
        if (spec.kind == CellKind::q3_prior_h) {
            result.executions.reserve(64U);
            if (spec.meta.prior_history_len > 0U) {
                populate_prior_executions(result.executions, spec.meta.prior_history_len);
            }
            if (result.executions.capacity() != 64U) {
                return fail("prior_h capacity_before != 64");
            }
        } else if (spec.kind == CellKind::q3_grow_warm && !spec.is_growing) {
            result.executions.reserve(64U);
        }

        book.newOrder(order, result);
        if (spec.kind == CellKind::q3_prior_h && result.executions.capacity() != 64U) {
            return fail("prior_h capacity_after != 64");
        }
        const OracleMatchResult ora_res = oracle.newOrder(order);

        const OracleSnapshot ora_snap = oracle.snapshot();
        const OracleSnapshot sut_snap = to_oracle_snapshot(book.snapshot());
        rec.expected_snapshot_digest = digest_snapshot(ora_snap);
        rec.snapshot_digest = digest_snapshot(sut_snap);

        rec.expected_counts = WorkCounts{
            .executions = ora_res.executions.size(),
            .same_side_depth_keys = ora_res.incoming_remaining_quantity > Quantity{0U} ? 1U : 0U,
            .submissions = 1U,
            .incoming_remaining = ora_res.incoming_remaining_quantity.value(),
        };
        rec.observed_counts = WorkCounts{
            .executions = result.executions.size(),
            .same_side_depth_keys = result.incoming_remaining_quantity > Quantity{0U} ? 1U : 0U,
            .submissions = 1U,
            .incoming_remaining = result.incoming_remaining_quantity.value(),
        };

        const auto sut_execs = to_oracle_executions(result.executions);
        rec.expected_work_digest =
            digest_work(true, order.id.value(), ora_res.incoming_remaining_quantity.value(),
                        ora_res.executions, rec.expected_counts,
                        collect_affected_depths(ora_snap, cmd.side, cmd.price, ora_res.executions,
                                                ora_res.incoming_remaining_quantity.value()));
        rec.work_digest =
            digest_work(true, result.incoming_order_id.value(),
                        result.incoming_remaining_quantity.value(), sut_execs, rec.observed_counts,
                        collect_affected_depths(sut_snap, cmd.side, cmd.price, sut_execs,
                                                result.incoming_remaining_quantity.value()));
        rec.expected_structural_work_digest = digest_structural_work(
            true, 0ULL, ora_res.incoming_remaining_quantity.value(), ora_res.executions,
            rec.expected_counts,
            collect_affected_depths(ora_snap, cmd.side, cmd.price, ora_res.executions,
                                    ora_res.incoming_remaining_quantity.value()));
        rec.structural_work_digest = digest_structural_work(
            true, 0ULL, result.incoming_remaining_quantity.value(), sut_execs, rec.observed_counts,
            collect_affected_depths(sut_snap, cmd.side, cmd.price, sut_execs,
                                    result.incoming_remaining_quantity.value()));
        rec.id_history.local_seed_count = fx.local_seed.size();
        rec.id_history.first_incoming_id = order.id.value();
        rec.id_history.last_incoming_id = order.id.value();

        if (const auto err = compare_work_counts(rec.expected_counts, rec.observed_counts)) {
            return fail(*err);
        }
        if (const auto err =
                compare_digests("work_digest", rec.expected_work_digest, rec.work_digest)) {
            return fail(*err);
        }
        if (const auto err = compare_snapshots(ora_snap, sut_snap)) {
            return fail(*err);
        }
        rec.passed = true;
        return rec;
    }

    // Exchange, exchange_snapshot, recorder_clear, ctrl_rejection, sustained_cycle.
    RecordingEventSink sink;
    EventPublisher publisher{sink};
    Exchange exchange{publisher};
    OracleExchange oracle;
    register_local_checked(exchange);
    if (!oracle.registerInstrument(kLocalInstrument)) {
        return fail("oracle duplicate local instrument");
    }
    if (spec.kind == CellKind::q4_routing) {
        register_remote_checked(exchange);
        if (!oracle.registerInstrument(kRemoteInstrument)) {
            return fail("oracle duplicate remote instrument");
        }
    }

    const bool do_prime = !(spec.kind == CellKind::q3_grow_warm && spec.is_growing);
    if (do_prime) {
        prime_exchange(exchange, sink);
        prime_oracle_exchange(oracle);
    }

    rec.id_history.local_seed_start = oracle.nextOrderId();
    seed_exchange(exchange, sink, fx.local_seed);
    seed_oracle_exchange(oracle, fx.local_seed);
    rec.id_history.local_seed_count = fx.local_seed.size();

    rec.id_history.remote_seed_start = oracle.nextOrderId();
    if (!fx.remote_seed.empty()) {
        seed_exchange(exchange, sink, fx.remote_seed);
        seed_oracle_exchange(oracle, fx.remote_seed);
    }
    rec.id_history.remote_seed_count = fx.remote_seed.size();

    if (spec.kind == CellKind::q5_snapshot) {
        const auto ora_snap = oracle.snapshot(kLocalInstrument);
        const auto sut_snap = exchange.snapshot(kLocalInstrument);
        if (!ora_snap.has_value() || !sut_snap.has_value()) {
            return fail("missing exchange snapshot");
        }
        const OracleSnapshot sut_ora = to_oracle_snapshot(*sut_snap);
        rec.expected_snapshot_digest = digest_snapshot(*ora_snap);
        rec.snapshot_digest = digest_snapshot(sut_ora);
        rec.expected_work_digest = rec.expected_snapshot_digest;
        rec.work_digest = rec.snapshot_digest;
        rec.expected_structural_work_digest = rec.expected_snapshot_digest;
        rec.structural_work_digest = rec.snapshot_digest;
        if (const auto err = compare_snapshots(*ora_snap, sut_ora)) {
            return fail(*err);
        }
        rec.passed = true;
        return rec;
    }

    if (spec.kind == CellKind::q5_recorder_clear) {
        if (spec.clear_sustained) {
            for (const MeasuredCommandSpec& cmd : fx.commands) {
                const auto sut_r =
                    exchange.newOrder(cmd.participant_id, NewOrderRequest{
                                                              .instrument_id = cmd.instrument_id,
                                                              .side = cmd.side,
                                                              .price = cmd.price,
                                                              .quantity = cmd.quantity,
                                                          });
                const auto ora_r = oracle.newOrder(cmd.participant_id, cmd.instrument_id, cmd.side,
                                                   cmd.price, cmd.quantity);
                if (!sut_r.has_value() || !ora_r.accepted) {
                    return fail("sustained recorder_clear setup order failed");
                }
            }
        } else {
            const MeasuredCommandSpec& cmd = fx.commands[0];
            const auto sut_r =
                exchange.newOrder(cmd.participant_id, NewOrderRequest{
                                                          .instrument_id = cmd.instrument_id,
                                                          .side = cmd.side,
                                                          .price = cmd.price,
                                                          .quantity = cmd.quantity,
                                                      });
            const auto ora_r = oracle.newOrder(cmd.participant_id, cmd.instrument_id, cmd.side,
                                               cmd.price, cmd.quantity);
            if (!sut_r.has_value() || !ora_r.accepted) {
                return fail("recorder_clear setup order failed");
            }
        }
        const auto [sut_priv, sut_pub] = count_sink_events(sink);
        const std::uint64_t ora_priv = oracle.privateEventCount();
        const std::uint64_t ora_pub = oracle.publicEventCount();
        sink.clear();
        oracle.clearEvents();
        const auto [post_priv, post_pub] = count_sink_events(sink);
        rec.expected_work_digest = digest_work_clear(ora_priv, ora_pub, oracle.privateEventCount(),
                                                     oracle.publicEventCount());
        rec.work_digest = digest_work_clear(sut_priv, sut_pub, post_priv, post_pub);
        rec.expected_structural_work_digest = rec.expected_work_digest;
        rec.structural_work_digest = rec.work_digest;
        const auto ora_snap = oracle.snapshot(kLocalInstrument);
        const auto sut_snap = exchange.snapshot(kLocalInstrument);
        if (!ora_snap.has_value() || !sut_snap.has_value()) {
            return fail("missing snapshot after recorder_clear");
        }
        rec.expected_snapshot_digest = digest_snapshot(*ora_snap);
        rec.snapshot_digest = digest_snapshot(to_oracle_snapshot(*sut_snap));
        if (const auto err =
                compare_digests("work_digest", rec.expected_work_digest, rec.work_digest)) {
            return fail(*err);
        }
        if (const auto err = compare_snapshots(*ora_snap, to_oracle_snapshot(*sut_snap))) {
            return fail(*err);
        }
        rec.passed = true;
        return rec;
    }

    if (spec.kind == CellKind::sustained_cycle) {
        rec.id_history.first_incoming_id = oracle.nextOrderId();
        std::uint64_t sut_digest = 0;
        std::uint64_t ora_digest = 0;
        rec.observed_counts = execute_sustained_cycle(exchange, sink, fx.commands, sut_digest);
        rec.expected_counts = execute_oracle_sustained_cycle(oracle, fx.commands, ora_digest);
        rec.id_history.last_incoming_id = oracle.nextOrderId() - 1ULL;
        rec.work_digest = sut_digest;
        rec.expected_work_digest = ora_digest;
        const auto ora_snap_chk = oracle.snapshot(kLocalInstrument);
        const auto sut_snap_chk = exchange.snapshot(kLocalInstrument);
        if (!ora_snap_chk.has_value() || !sut_snap_chk.has_value()) {
            return fail("missing snapshot after sustained cycle");
        }
        rec.expected_structural_work_digest = digest_structural_sustained(
            rec.expected_counts, ora_snap_chk->bids.empty() && ora_snap_chk->asks.empty());
        rec.structural_work_digest = digest_structural_sustained(
            rec.observed_counts, sut_snap_chk->bids.empty() && sut_snap_chk->asks.empty());

        const auto ora_snap = oracle.snapshot(kLocalInstrument);
        const auto sut_snap = exchange.snapshot(kLocalInstrument);
        if (!ora_snap.has_value() || !sut_snap.has_value()) {
            return fail("missing snapshot after sustained cycle");
        }
        const OracleSnapshot sut_ora = to_oracle_snapshot(*sut_snap);
        rec.expected_snapshot_digest = digest_snapshot(*ora_snap);
        rec.snapshot_digest = digest_snapshot(sut_ora);

        if (!sut_ora.bids.empty() || !sut_ora.asks.empty()) {
            return fail("book not empty after sustained cycle");
        }
        if (rec.expected_counts.submissions != 66U || rec.expected_counts.executions != 64U ||
            rec.expected_counts.fills != 128U || rec.expected_counts.trades != 64U ||
            rec.expected_counts.depth_updates != 72U ||
            rec.expected_counts.private_events != 128U ||
            rec.expected_counts.public_events != 136U) {
            return fail("oracle sustained cycle counts deviate from contract 66/64/128/64/72");
        }
        if (const auto err = compare_work_counts(rec.expected_counts, rec.observed_counts)) {
            return fail(*err);
        }
        if (const auto err =
                compare_digests("work_digest", rec.expected_work_digest, rec.work_digest)) {
            return fail(*err);
        }
        if (const auto err = compare_snapshots(*ora_snap, sut_ora)) {
            return fail(*err);
        }
        rec.passed = true;
        return rec;
    }

    // Single Exchange submission (q1_insert, q1_match_state, q2_sweep, q3_grow_warm, q4_routing,
    // ctrl_rejection).
    const MeasuredCommandSpec& cmd = fx.commands[0];
    const std::uint64_t id_before = oracle.nextOrderId();
    const auto sut_res =
        exchange.newOrder(cmd.participant_id, NewOrderRequest{
                                                  .instrument_id = cmd.instrument_id,
                                                  .side = cmd.side,
                                                  .price = cmd.price,
                                                  .quantity = cmd.quantity,
                                              });
    const OracleSubmissionOutcome ora_out =
        oracle.newOrder(cmd.participant_id, cmd.instrument_id, cmd.side, cmd.price, cmd.quantity);

    const SinkEventSummary summary = summarize_sink(sink);
    const auto ora_snap = oracle.snapshot(kLocalInstrument);
    const auto sut_snap = exchange.snapshot(kLocalInstrument);
    if (!ora_snap.has_value() || !sut_snap.has_value()) {
        return fail("missing exchange local snapshot");
    }
    const OracleSnapshot sut_ora = to_oracle_snapshot(*sut_snap);
    rec.expected_snapshot_digest = digest_snapshot(*ora_snap);
    rec.snapshot_digest = digest_snapshot(sut_ora);

    if (sut_res.has_value() != ora_out.accepted) {
        return fail("accepted flag mismatch between exchange and oracle");
    }

    rec.expected_counts = ora_out.counts;
    rec.observed_counts.submissions = 1U;
    rec.observed_counts.fills = summary.fills;
    rec.observed_counts.trades = summary.trades;
    rec.observed_counts.depth_updates = summary.depth_updates;
    rec.observed_counts.rejections = summary.rejections;
    rec.observed_counts.private_events = summary.private_events;
    rec.observed_counts.public_events = summary.public_events;
    rec.observed_counts.executions = summary.trades;

    std::uint64_t sut_id_or_rej = 0;
    std::uint64_t ora_id_or_rej = 0;
    std::vector<OracleExecution> sut_execs;
    std::uint32_t sut_incoming_rem = 0;

    if (sut_res.has_value()) {
        sut_id_or_rej = sut_res->value();
        ora_id_or_rej = ora_out.order_id.value();
        rec.observed_counts.ids_consumed = 1U;
        rec.id_history.first_incoming_id = sut_id_or_rej;
        rec.id_history.last_incoming_id = sut_id_or_rej;
        sut_execs = extract_executions_from_sink(sink, cmd.participant_id, *sut_res);
        std::uint32_t executed_sum = 0;
        for (const OracleExecution& ex : sut_execs) {
            executed_sum += ex.executed_quantity.value();
        }
        if (executed_sum > cmd.quantity.value()) {
            return fail("executed_sum > incoming quantity");
        }
        sut_incoming_rem = cmd.quantity.value() - executed_sum;
        rec.observed_counts.incoming_remaining = sut_incoming_rem;
        rec.observed_counts.same_side_depth_keys = sut_incoming_rem > 0U ? 1U : 0U;
    } else {
        sut_id_or_rej = static_cast<std::uint64_t>(sut_res.error());
        ora_id_or_rej = static_cast<std::uint64_t>(ora_out.reject_reason);
        if (oracle.nextOrderId() != id_before) {
            return fail("oracle consumed ID on reject");
        }
        if (spec.sub_variant == "reject_zero_on_unknown" &&
            sut_res.error() != RejectReason::zero_quantity) {
            return fail("reject_zero_on_unknown precedence violated");
        }
        if (!summary.last_rejection.has_value() || *summary.last_rejection != sut_res.error()) {
            return fail("rejection event missing or wrong reason");
        }
    }

    rec.expected_work_digest =
        digest_work(ora_out.accepted, ora_id_or_rej, ora_out.incoming_remaining, ora_out.executions,
                    rec.expected_counts,
                    collect_affected_depths(*ora_snap, cmd.side, cmd.price, ora_out.executions,
                                            ora_out.incoming_remaining));
    rec.work_digest = digest_work(
        sut_res.has_value(), sut_id_or_rej, sut_incoming_rem, sut_execs, rec.observed_counts,
        collect_affected_depths(sut_ora, cmd.side, cmd.price, sut_execs, sut_incoming_rem));
    rec.expected_structural_work_digest = digest_structural_work(
        ora_out.accepted,
        ora_out.accepted ? 0ULL : static_cast<std::uint64_t>(ora_out.reject_reason),
        ora_out.incoming_remaining, ora_out.executions, rec.expected_counts,
        collect_affected_depths(*ora_snap, cmd.side, cmd.price, ora_out.executions,
                                ora_out.incoming_remaining));
    rec.structural_work_digest = digest_structural_work(
        sut_res.has_value(),
        sut_res.has_value() ? 0ULL : static_cast<std::uint64_t>(sut_res.error()), sut_incoming_rem,
        sut_execs, rec.observed_counts,
        collect_affected_depths(sut_ora, cmd.side, cmd.price, sut_execs, sut_incoming_rem));

    if (spec.kind == CellKind::q4_routing) {
        const auto ora_remote = oracle.snapshot(kRemoteInstrument);
        const auto sut_remote = exchange.snapshot(kRemoteInstrument);
        if (!ora_remote.has_value() || !sut_remote.has_value()) {
            return fail("missing remote snapshot");
        }
        if (const auto err = compare_snapshots(*ora_remote, to_oracle_snapshot(*sut_remote))) {
            return fail("remote book altered: " + *err);
        }
    }

    if (const auto err = compare_work_counts(rec.expected_counts, rec.observed_counts)) {
        return fail(*err);
    }
    if (const auto err =
            compare_digests("work_digest", rec.expected_work_digest, rec.work_digest)) {
        return fail(*err);
    }
    if (const auto err = compare_snapshots(*ora_snap, sut_ora)) {
        return fail(*err);
    }
    rec.passed = true;
    return rec;
}

}  // namespace gojupa::b1
