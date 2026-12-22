#include "b1_alloc_hooks.hpp"
#include "b1_types.hpp"
#include "b1_workloads.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace gojupa;
using namespace gojupa::b1;

struct AllocCellRecord {
    std::string cell_id;
    std::string mode;
    std::size_t ops{0};
    AllocCounters totals;
    std::optional<std::uint64_t> observable_capacity_before{};
    std::optional<std::uint64_t> observable_capacity_after{};
    std::string private_capacity_status;
    D080Kind d080{D080Kind::none};
};

[[nodiscard]] bool check_d080(const AllocCellRecord& rec, std::string& violation)
{
    if (rec.d080 == D080Kind::none) {
        return true;
    }
    if (rec.totals.alloc_calls != 0U) {
        std::ostringstream oss;
        oss << rec.cell_id << " (" << rec.mode << "): alloc_calls=" << rec.totals.alloc_calls
            << " violates D080";
        violation = oss.str();
        return false;
    }
    if (rec.d080 == D080Kind::no_alloc_no_free && rec.totals.free_calls != 0U) {
        std::ostringstream oss;
        oss << rec.cell_id << " (" << rec.mode << "): free_calls=" << rec.totals.free_calls
            << " violates D080 read invariant";
        violation = oss.str();
        return false;
    }
    return true;
}

[[nodiscard]] AllocCellRecord measure_single_op_alloc(const CellSpec& spec, const CellFixture& fx)
{
    AllocCellRecord rec;
    rec.cell_id = spec.meta.cell_id;
    rec.mode = "single_op";
    rec.ops = 1U;
    rec.private_capacity_status = spec.meta.private_capacity_status;
    rec.d080 = spec.meta.d080;

    if (spec.kind == CellKind::q6_ladder_read) {
        PriceLadder ladder;
        seed_ladder(ladder, fx.local_seed);
        const AllocScope scope;
        if (spec.sub_variant == "lowest_price_empty" ||
            spec.sub_variant == "lowest_price_occupied") {
            auto p = ladder.lowestPrice();
            do_not_optimize(p);
        } else if (spec.sub_variant == "highest_price_empty" ||
                   spec.sub_variant == "highest_price_occupied") {
            auto p = ladder.highestPrice();
            do_not_optimize(p);
        } else {
            if (!fx.query_price.has_value()) {
                fail_stop();
            }
            Price q = *fx.query_price;
            do_not_optimize(q);
            auto d = ladder.depthAt(q);
            do_not_optimize(d);
        }
        rec.totals = scope.elapsed();
        return rec;
    }

    if (spec.kind == CellKind::q1_insert && spec.meta.boundary == BoundaryKind::ladder) {
        PriceLadder ladder;
        seed_ladder(ladder, fx.local_seed);
        const MeasuredCommandSpec& cmd = fx.commands[0];
        const Order order{
            .id = OrderId{static_cast<std::uint64_t>(fx.local_seed.size())},
            .price = cmd.price,
            .quantity = must_positive(cmd.quantity.value()),
            .side = cmd.side,
        };
        const AllocScope scope;
        ladder.addRestingOrder(order);
        rec.totals = scope.elapsed();
        return rec;
    }

    if (spec.kind == CellKind::q1_match_state && spec.meta.boundary == BoundaryKind::ladder) {
        PriceLadder ladder;
        seed_ladder(ladder, fx.local_seed);
        const MeasuredCommandSpec& cmd = fx.commands[0];
        const PositiveQuantity req = must_positive(cmd.quantity.value());
        const AllocScope scope;
        Execution ex =
            cmd.side == Side::buy ? ladder.matchLowestOrder(req) : ladder.matchHighestOrder(req);
        do_not_optimize(ex);
        rec.totals = scope.elapsed();
        return rec;
    }

    if (spec.kind == CellKind::q5_snapshot) {
        const bool is_exchange = spec.sub_variant.starts_with("exchange_snapshot");
        OrderBook book;
        MatchResult scratch{
            .incoming_order_id = OrderId{0U},
            .incoming_remaining_quantity = Quantity{0U},
            .executions = {},
        };
        RecordingEventSink sink;
        EventPublisher publisher{sink};
        Exchange exchange{publisher};
        if (is_exchange) {
            register_local_checked(exchange);
            prime_exchange(exchange, sink);
            seed_exchange(exchange, sink, fx.local_seed);
        } else {
            seed_book(book, fx.local_seed, scratch);
        }

        if (!spec.is_destroy) {
            const AllocScope scope;
            auto snap = is_exchange ? exchange.snapshot(kLocalInstrument)
                                    : std::optional<BookSnapshot>(book.snapshot());
            if (snap.has_value()) {
                auto* bptr = snap->bids.data();
                auto* aptr = snap->asks.data();
                do_not_optimize(bptr);
                do_not_optimize(aptr);
            }
            rec.totals = scope.elapsed();
        } else {
            auto snap = is_exchange ? exchange.snapshot(kLocalInstrument)
                                    : std::optional<BookSnapshot>(book.snapshot());
            const AllocScope scope;
            snap.reset();
            rec.totals = scope.elapsed();
        }
        return rec;
    }

    if (spec.meta.boundary == BoundaryKind::book) {
        OrderBook book;
        MatchResult scratch{
            .incoming_order_id = OrderId{0U},
            .incoming_remaining_quantity = Quantity{0U},
            .executions = {},
        };
        seed_book(book, fx.local_seed, scratch);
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
            rec.observable_capacity_before = result.executions.capacity();
        } else if (spec.kind == CellKind::q3_grow_warm) {
            if (!spec.is_growing) {
                result.executions.reserve(64U);
            }
            rec.observable_capacity_before = result.executions.capacity();
        }
        const MeasuredCommandSpec& cmd = fx.commands[0];
        const Order order{
            .id = OrderId{static_cast<std::uint64_t>(fx.local_seed.size())},
            .price = cmd.price,
            .quantity = must_positive(cmd.quantity.value()),
            .side = cmd.side,
        };
        const AllocScope scope;
        book.newOrder(order, result);
        rec.totals = scope.elapsed();
        if (spec.kind == CellKind::q3_prior_h || spec.kind == CellKind::q3_grow_warm) {
            rec.observable_capacity_after = result.executions.capacity();
        }
        return rec;
    }

    // Exchange, recorder_clear, ctrl_rejection, sustained_cycle.
    RecordingEventSink sink;
    EventPublisher publisher{sink};
    Exchange exchange{publisher};
    register_local_checked(exchange);
    if (spec.kind == CellKind::q4_routing) {
        register_remote_checked(exchange);
    }
    const bool do_prime = !(spec.kind == CellKind::q3_grow_warm && spec.is_growing);
    if (do_prime) {
        prime_exchange(exchange, sink);
    }
    seed_exchange(exchange, sink, fx.local_seed);
    if (!fx.remote_seed.empty()) {
        seed_exchange(exchange, sink, fx.remote_seed);
    }

    if (spec.kind == CellKind::q5_recorder_clear) {
        for (const MeasuredCommandSpec& cmd : fx.commands) {
            const auto res =
                exchange.newOrder(cmd.participant_id, NewOrderRequest{
                                                          .instrument_id = cmd.instrument_id,
                                                          .side = cmd.side,
                                                          .price = cmd.price,
                                                          .quantity = cmd.quantity,
                                                      });
            if (!res.has_value()) {
                fail_stop();
            }
        }
        const AllocScope scope;
        sink.clear();
        rec.totals = scope.elapsed();
        return rec;
    }

    if (spec.kind == CellKind::sustained_cycle) {
        // One warm-up cycle before measuring steady-state cycle allocations.
        for (const MeasuredCommandSpec& cmd : fx.commands) {
            const auto res =
                exchange.newOrder(cmd.participant_id, NewOrderRequest{
                                                          .instrument_id = cmd.instrument_id,
                                                          .side = cmd.side,
                                                          .price = cmd.price,
                                                          .quantity = cmd.quantity,
                                                      });
            if (!res.has_value()) {
                fail_stop();
            }
        }
        sink.clear();

        const AllocScope scope;
        for (const MeasuredCommandSpec& cmd : fx.commands) {
            const auto res =
                exchange.newOrder(cmd.participant_id, NewOrderRequest{
                                                          .instrument_id = cmd.instrument_id,
                                                          .side = cmd.side,
                                                          .price = cmd.price,
                                                          .quantity = cmd.quantity,
                                                      });
            if (!res.has_value()) {
                fail_stop();
            }
        }
        sink.clear();
        rec.totals = scope.elapsed();
        return rec;
    }

    const MeasuredCommandSpec& cmd = fx.commands[0];
    const NewOrderRequest req{
        .instrument_id = cmd.instrument_id,
        .side = cmd.side,
        .price = cmd.price,
        .quantity = cmd.quantity,
    };
    const AllocScope scope;
    auto res = exchange.newOrder(cmd.participant_id, req);
    do_not_optimize(res);
    rec.totals = scope.elapsed();
    return rec;
}

// Multi-op steady traces specifically catching std::deque chunk boundaries and map node erasures.
[[nodiscard]] AllocCellRecord measure_d080_steady_trace(const CellSpec& spec, const CellFixture& fx)
{
    AllocCellRecord rec;
    rec.cell_id = spec.meta.cell_id;
    rec.mode = "d080_steady_trace";
    rec.private_capacity_status = spec.meta.private_capacity_status;
    rec.d080 = spec.meta.d080;

    if (spec.kind == CellKind::q6_ladder_read) {
        constexpr std::size_t kOps = 1000U;
        rec.ops = kOps;
        PriceLadder ladder;
        seed_ladder(ladder, fx.local_seed);
        const AllocScope scope;
        for (std::size_t i = 0; i < kOps; ++i) {
            if (spec.sub_variant == "lowest_price_empty" ||
                spec.sub_variant == "lowest_price_occupied") {
                auto p = ladder.lowestPrice();
                do_not_optimize(p);
            } else if (spec.sub_variant == "highest_price_empty" ||
                       spec.sub_variant == "highest_price_occupied") {
                auto p = ladder.highestPrice();
                do_not_optimize(p);
            } else {
                if (!fx.query_price.has_value()) {
                    fail_stop();
                }
                Price q = *fx.query_price;
                do_not_optimize(q);
                auto d = ladder.depthAt(q);
                do_not_optimize(d);
            }
        }
        rec.totals = scope.elapsed();
        return rec;
    }

    // q1_match_state ladder steady traces.
    PriceLadder ladder;
    const Side rest_side = opposite_side(spec.incoming_side);
    const std::int64_t start_tick =
        spec.incoming_side == Side::buy ? kBasePriceTick : kBasePriceTick - 1;
    const std::int64_t step = spec.incoming_side == Side::buy ? 1 : -1;
    const std::uint32_t p = spec.meta.price_levels;
    std::size_t ops = 0;

    if (spec.sub_variant == "match_partial") {
        ops = 512U;
        std::vector<SeedOrderSpec> seed = fx.local_seed;
        seed[0].quantity = must_positive(513U);
        seed_ladder(ladder, seed);
    } else if (spec.sub_variant == "match_full_with_successor") {
        // 513 unit orders at best level crosses multiple libc++ std::deque chunks on pop_front.
        ops = 512U;
        std::uint64_t id = 0;
        for (std::uint32_t j = 0; j < 513U; ++j) {
            ladder.addRestingOrder(Order{
                .id = OrderId{id++},
                .price = Price::fromWhole(start_tick),
                .quantity = must_positive(1U),
                .side = rest_side,
            });
        }
        for (std::uint32_t i = 1U; i < p; ++i) {
            ladder.addRestingOrder(Order{
                .id = OrderId{id++},
                .price = Price::fromWhole(start_tick + step * static_cast<std::int64_t>(i)),
                .quantity = must_positive(1U),
                .side = rest_side,
            });
        }
    } else {
        // match_last_order_removed: erase all P single-order levels down to empty.
        ops = p;
        std::uint64_t id = 0;
        for (std::uint32_t i = 0; i < p; ++i) {
            ladder.addRestingOrder(Order{
                .id = OrderId{id++},
                .price = Price::fromWhole(start_tick + step * static_cast<std::int64_t>(i)),
                .quantity = must_positive(1U),
                .side = rest_side,
            });
        }
    }

    rec.ops = ops;
    const PositiveQuantity req = must_positive(1U);
    const AllocScope scope;
    for (std::size_t i = 0; i < ops; ++i) {
        Execution ex = spec.incoming_side == Side::buy ? ladder.matchLowestOrder(req)
                                                       : ladder.matchHighestOrder(req);
        do_not_optimize(ex);
    }
    rec.totals = scope.elapsed();
    return rec;
}

}  // namespace

int main(int argc, char** argv)
{
    bool selftest_only = false;
    std::string out_dir = ".";
    std::uint64_t seed = kDefaultSeed;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg{argv[i]};
        if (arg == "--selftest") {
            selftest_only = true;
        } else if (arg.starts_with("--out-dir=")) {
            out_dir = std::string(arg.substr(10));
        } else if (arg.starts_with("--seed=")) {
            seed = std::strtoull(std::string(arg.substr(7)).c_str(), nullptr, 10);
        } else {
            std::cerr << "Unknown argument: " << arg << '\n';
            return 2;
        }
    }

    const auto controls = run_alloc_controls();
    bool controls_ok = true;
    for (const AllocControlResult& c : controls) {
        if (!c.passed) {
            controls_ok = false;
            std::cerr << "[FAIL] alloc control " << c.name << ": " << c.error << '\n';
        }
    }
    const bool neg_d080_caught = run_d080_negative_control();
    if (!neg_d080_caught) {
        std::cerr << "[FAIL] D080 negative control did not detect allocation\n";
    }

    if (selftest_only) {
        std::cout << "Alloc selftest: controls_ok=" << (controls_ok ? "true" : "false")
                  << " d080_negative_caught=" << (neg_d080_caught ? "true" : "false") << '\n';
        return (controls_ok && neg_d080_caught) ? 0 : 1;
    }

    if (!controls_ok || !neg_d080_caught) {
        return 1;
    }

    std::filesystem::create_directories(out_dir);
    const auto catalog = build_catalog();
    std::vector<AllocCellRecord> records;
    std::vector<std::string> violations;
    records.reserve(catalog.size() + 43U);

    for (const CellSpec& spec : catalog) {
        const CellFixture fx = build_fixture(spec, seed);
        AllocCellRecord rec = measure_single_op_alloc(spec, fx);
        std::string violation;
        if (!check_d080(rec, violation)) {
            violations.push_back(std::move(violation));
        }
        records.push_back(std::move(rec));

        if (spec.meta.d080 != D080Kind::none) {
            AllocCellRecord trace = measure_d080_steady_trace(spec, fx);
            std::string trace_violation;
            if (!check_d080(trace, trace_violation)) {
                violations.push_back(std::move(trace_violation));
            }
            records.push_back(std::move(trace));
        }
    }

    const bool d080_passed = violations.empty();
    const std::string out_path = out_dir + "/allocations.json";
    std::ofstream out(out_path);
    if (!out) {
        std::cerr << "Failed to open " << out_path << '\n';
        return 1;
    }

    constexpr std::string_view kCoverage =
        "Covers C++ global operator new/new[]/delete/delete[] (ordinary, nothrow, sized, array, "
        "aligned). Sized-delete overloads are verified directly via positive_sized_delete even "
        "when compiler -fsized-deallocation defaults off. Does not observe direct "
        "malloc/calloc/realloc/free, mmap/munmap, OS page faults, or internal C-library "
        "allocations.";

    auto per_op = [](std::uint64_t total, std::size_t ops) -> double {
        return ops > 0U ? static_cast<double>(total) / static_cast<double>(ops) : 0.0;
    };

    out << "{\n"
        << "  \"schema_version\": " << json_string(kSchemaVersion) << ",\n"
        << "  \"generator_version\": " << json_string(kGeneratorVersion) << ",\n"
        << "  \"seed\": " << seed << ",\n"
        << "  \"coverage_statement\": " << json_string(kCoverage) << ",\n"
        << "  \"d080_negative_control_caught\": " << (neg_d080_caught ? "true" : "false") << ",\n"
        << "  \"controls\": [\n";
    for (std::size_t i = 0; i < controls.size(); ++i) {
        const AllocControlResult& c = controls[i];
        out << "    {\"name\":" << json_string(c.name)
            << ",\"passed\":" << (c.passed ? "true" : "false")
            << ",\"alloc_calls\":" << c.counters.alloc_calls
            << ",\"requested_bytes\":" << c.counters.requested_bytes
            << ",\"free_calls\":" << c.counters.free_calls
            << ",\"array_alloc_calls\":" << c.counters.array_alloc_calls
            << ",\"aligned_alloc_calls\":" << c.counters.aligned_alloc_calls
            << ",\"sized_delete_calls\":" << c.counters.sized_delete_calls
            << ",\"null_deletes\":" << c.counters.null_deletes << "}"
            << (i + 1U < controls.size() ? "," : "") << "\n";
    }
    out << "  ],\n"
        << "  \"d080_passed\": " << (d080_passed ? "true" : "false") << ",\n"
        << "  \"d080_violations\": [";
    for (std::size_t i = 0; i < violations.size(); ++i) {
        if (i > 0U) {
            out << ", ";
        }
        out << json_string(violations[i]);
    }
    out << "],\n"
        << "  \"cells\": [\n";
    for (std::size_t i = 0; i < records.size(); ++i) {
        const AllocCellRecord& r = records[i];
        out << "    {\"cell_id\":" << json_string(r.cell_id) << ",\"mode\":" << json_string(r.mode)
            << ",\"ops\":" << r.ops << std::fixed << std::setprecision(4)
            << ",\"alloc_calls_per_op\":" << per_op(r.totals.alloc_calls, r.ops)
            << ",\"requested_bytes_per_op\":" << per_op(r.totals.requested_bytes, r.ops)
            << ",\"free_calls_per_op\":" << per_op(r.totals.free_calls, r.ops)
            << ",\"array_alloc_calls_per_op\":" << per_op(r.totals.array_alloc_calls, r.ops)
            << ",\"aligned_alloc_calls_per_op\":" << per_op(r.totals.aligned_alloc_calls, r.ops)
            << ",\"sized_delete_calls_per_op\":" << per_op(r.totals.sized_delete_calls, r.ops)
            << ",\"null_deletes_per_op\":" << per_op(r.totals.null_deletes, r.ops)
            << ",\"observable_capacity_before\":" << json_opt_u64(r.observable_capacity_before)
            << ",\"observable_capacity_after\":" << json_opt_u64(r.observable_capacity_after)
            << ",\"private_capacity_status\":" << json_string(r.private_capacity_status) << "}"
            << (i + 1U < records.size() ? "," : "") << "\n";
    }
    out << "  ]\n}\n";

    std::cout << "Allocations: " << records.size()
              << " records, d080_passed=" << (d080_passed ? "true" : "false") << " -> " << out_path
              << '\n';
    return d080_passed ? 0 : 1;
}
