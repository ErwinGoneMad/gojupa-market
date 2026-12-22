#pragma once

#include "b1_oracle.hpp"
#include "b1_types.hpp"
#include "b1_workloads.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <optional>
#include <random>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace gojupa::b1 {

struct RunnerConfig {
    std::string mode{"validate"};
    std::uint64_t seed{kDefaultSeed};
    std::size_t samples{2000U};
    std::optional<std::size_t> sweep_samples{};
    std::size_t batch_samples{200U};
    std::size_t warmup{1000U};
    double sustained_seconds{0.5};
    std::size_t sustained_batches{3U};
    std::string run_id{"run_0"};
    std::size_t run_index{0U};
    std::string out_dir{"."};
    std::string cell_filter;
    bool companion_batches{true};
};

[[nodiscard]] inline std::string utc_now_iso8601()
{
    const auto now = std::chrono::system_clock::now();
    const std::time_t tt = std::chrono::system_clock::to_time_t(now);
    std::tm utc_tm{};
    gmtime_r(&tt, &utc_tm);
    std::ostringstream oss;
    oss << std::put_time(&utc_tm, "%Y-%m-%dT%H:%M:%SZ");
    return oss.str();
}

[[nodiscard]] inline std::string read_loadavg_json()
{
    double load[3]{0.0, 0.0, 0.0};
    if (::getloadavg(load, 3) != 3) {
        return "null";
    }
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(3) << "[" << load[0] << "," << load[1] << "," << load[2]
        << "]";
    return oss.str();
}

[[nodiscard]] inline std::uint64_t estimate_ladder_bytes(std::uint32_t levels,
                                                         std::uint32_t orders) noexcept
{
    return static_cast<std::uint64_t>(orders) * (sizeof(Order) + 8ULL) +
           static_cast<std::uint64_t>(levels) * 160ULL;
}

[[nodiscard]] inline std::uint64_t estimate_exchange_bytes(std::uint32_t local_levels,
                                                           std::uint32_t local_orders,
                                                           std::uint32_t remote_orders) noexcept
{
    const std::uint32_t remote_levels = remote_orders > 0U ? 256U : 0U;
    return estimate_ladder_bytes(local_levels, local_orders) +
           estimate_ladder_bytes(remote_levels, remote_orders) +
           (static_cast<std::uint64_t>(local_orders) + static_cast<std::uint64_t>(remote_orders)) *
               64ULL;
}

[[nodiscard]] inline std::vector<CellSpec> filter_catalog(const std::vector<CellSpec>& full,
                                                          std::string_view substr)
{
    if (substr.empty()) {
        return full;
    }
    std::vector<CellSpec> out;
    for (const CellSpec& spec : full) {
        if (spec.meta.cell_id.find(substr) != std::string::npos) {
            out.push_back(spec);
        }
    }
    return out;
}

[[nodiscard]] inline std::vector<std::size_t>
build_randomized_order(const std::vector<CellSpec>& catalog, std::uint64_t order_seed)
{
    std::map<std::string, std::vector<std::size_t>> groups;
    for (std::size_t i = 0; i < catalog.size(); ++i) {
        groups[catalog[i].meta.pair_key].push_back(i);
    }
    std::vector<std::string> keys;
    keys.reserve(groups.size());
    for (const auto& [k, v] : groups) {
        (void)v;
        keys.push_back(k);
    }

    std::mt19937_64 rng(order_seed);
    std::shuffle(keys.begin(), keys.end(), rng);

    std::vector<std::size_t> order;
    order.reserve(catalog.size());
    for (const std::string& k : keys) {
        auto& indices = groups.at(k);
        std::shuffle(indices.begin(), indices.end(), rng);
        for (const std::size_t idx : indices) {
            order.push_back(idx);
        }
    }
    return order;
}

struct BatchRecord {
    std::string cell_id;
    std::string mode{"single_op"};
    std::size_t batch_idx{0};
    std::size_t ops{0};
    std::int64_t total_elapsed_ns{0};
    bool digest_ok{false};
    bool counts_ok{false};
    std::uint64_t expected_work_digest{0};
    std::uint64_t observed_work_digest{0};
};

struct SustainedBatchMetric {
    std::size_t batch_idx{0};
    std::uint64_t cycles{0};
    std::uint64_t submissions{0};
    std::uint64_t executions{0};
    std::uint64_t fills{0};
    std::uint64_t trades{0};
    std::uint64_t depth_updates{0};
    std::uint64_t private_events{0};
    std::uint64_t public_events{0};
    std::int64_t batch_elapsed_ns{0};
    double submissions_per_sec{0.0};
    double executions_per_sec{0.0};
    double ns_per_cycle{0.0};
};

struct SustainedMetrics {
    std::uint64_t cycles{0};
    std::uint64_t submissions{0};
    std::uint64_t executions{0};
    std::uint64_t fills{0};
    std::uint64_t trades{0};
    std::uint64_t depth_updates{0};
    std::uint64_t private_events{0};
    std::uint64_t public_events{0};
    double submissions_per_sec{0.0};
    double executions_per_sec{0.0};
    double ns_per_cycle{0.0};
    std::vector<SustainedBatchMetric> batches;
};

struct CellRunMeta {
    CellMeta meta;
    std::string measurement_mode;
    std::size_t batch_size{1U};
    std::size_t sample_count{0U};
    double cell_wall_sec{0.0};
    double warmup_wall_sec{0.0};
    double primary_wall_sec{0.0};
    double companion_wall_sec{0.0};
    std::size_t zero_tick_count{0U};
    double zero_tick_fraction{0.0};
    std::optional<std::int64_t> warmup_first_half_median_ns{};
    std::optional<std::int64_t> warmup_second_half_median_ns{};
    std::size_t batch_verifications_passed{0U};
    std::size_t batch_verifications_total{0U};
    std::uint64_t estimated_peak_batch_bytes{0U};
    std::optional<std::uint64_t> observable_capacity_before{};
    std::optional<std::uint64_t> observable_capacity_after{};
    IdHistory id_history;
    std::size_t execution_order_index{0U};
    std::optional<std::size_t> companion_batch_size{};
    std::size_t companion_sample_count{0U};
    std::optional<SustainedMetrics> sustained_metrics{};
    std::uint64_t fixture_digest{0ULL};
    WorkCounts expected_counts;
};

[[nodiscard]] inline double elapsed_sec(std::chrono::steady_clock::time_point t0,
                                        std::chrono::steady_clock::time_point t1) noexcept
{
    return static_cast<double>(
               std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count()) /
           1e6;
}

struct CanaryResult {
    std::string cell_id;
    std::size_t sample_count{0};
    std::int64_t p50_ns{0};
    std::int64_t p95_ns{0};
    std::int64_t min_ns{0};
    std::int64_t max_ns{0};
    double zero_tick_fraction{0.0};
};

[[nodiscard]] inline std::pair<std::optional<std::int64_t>, std::optional<std::int64_t>>
compute_warmup_halves(const std::vector<std::int64_t>& warmup_ns)
{
    if (warmup_ns.size() < 2U) {
        return {std::nullopt, std::nullopt};
    }
    const std::size_t mid = warmup_ns.size() / 2U;
    std::vector<std::int64_t> first(warmup_ns.begin(),
                                    warmup_ns.begin() + static_cast<std::ptrdiff_t>(mid));
    std::vector<std::int64_t> second(warmup_ns.begin() + static_cast<std::ptrdiff_t>(mid),
                                     warmup_ns.end());
    return {sort_and_nearest_rank(std::move(first), 0.50),
            sort_and_nearest_rank(std::move(second), 0.50)};
}

[[nodiscard]] inline std::string format_canary_json(const CanaryResult& c)
{
    std::ostringstream oss;
    oss << "{\"cell_id\":" << json_string(c.cell_id) << ",\"sample_count\":" << c.sample_count
        << ",\"p50_ns\":" << c.p50_ns << ",\"p95_ns\":" << c.p95_ns << ",\"min_ns\":" << c.min_ns
        << ",\"max_ns\":" << c.max_ns << ",\"zero_tick_fraction\":" << std::fixed
        << std::setprecision(6) << c.zero_tick_fraction << "}";
    return oss.str();
}

[[nodiscard]] inline CanaryResult run_canary(std::uint64_t seed, std::size_t sample_count = 500U,
                                             std::size_t warmup_count = 200U)
{
    using Clock = std::chrono::steady_clock;
    const auto catalog = build_catalog();
    const std::string_view target_id = "q2_sweep_grid__book__exact__buy__F=16_L=4";
    const CellSpec* spec = nullptr;
    for (const CellSpec& s : catalog) {
        if (s.meta.cell_id == target_id) {
            spec = &s;
            break;
        }
    }
    if (spec == nullptr) {
        fail_stop();
    }

    const CellFixture fx = build_fixture(*spec, seed);
    OrderBook book;
    MatchResult scratch{
        .incoming_order_id = OrderId{0U},
        .incoming_remaining_quantity = Quantity{0U},
        .executions = {},
    };
    seed_book(book, fx.local_seed, scratch);
    std::uint64_t next_id = fx.local_seed.size();
    MatchResult result{
        .incoming_order_id = OrderId{0U},
        .incoming_remaining_quantity = Quantity{0U},
        .executions = {},
    };
    result.executions.reserve(64U);
    const MeasuredCommandSpec& cmd = fx.commands[0];

    for (std::size_t i = 0; i < warmup_count; ++i) {
        const Order order{
            .id = OrderId{next_id++},
            .price = cmd.price,
            .quantity = must_positive(cmd.quantity.value()),
            .side = cmd.side,
        };
        book.newOrder(order, result);
        do_not_optimize(result.executions.size());
        reset_sweep_in_place_book(book, *spec, fx, scratch, next_id);
    }

    std::vector<std::int64_t> samples;
    samples.reserve(sample_count);
    std::size_t zero_ticks = 0;
    for (std::size_t i = 0; i < sample_count; ++i) {
        const Order order{
            .id = OrderId{next_id++},
            .price = cmd.price,
            .quantity = must_positive(cmd.quantity.value()),
            .side = cmd.side,
        };
        const auto t0 = Clock::now();
        book.newOrder(order, result);
        const std::size_t exec_count = result.executions.size();
        do_not_optimize(exec_count);
        const auto t1 = Clock::now();
        const auto ns = static_cast<std::int64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count());
        samples.push_back(ns);
        if (ns == 0) {
            zero_ticks += 1U;
        }
        reset_sweep_in_place_book(book, *spec, fx, scratch, next_id);
    }

    std::sort(samples.begin(), samples.end());
    CanaryResult cr;
    cr.cell_id = std::string(target_id);
    cr.sample_count = sample_count;
    cr.min_ns = samples.empty() ? 0 : samples.front();
    cr.max_ns = samples.empty() ? 0 : samples.back();
    cr.p50_ns = sort_and_nearest_rank(samples, 0.50);
    cr.p95_ns = sort_and_nearest_rank(std::move(samples), 0.95);
    cr.zero_tick_fraction =
        sample_count > 0U ? static_cast<double>(zero_ticks) / static_cast<double>(sample_count)
                          : 0.0;
    return cr;
}

inline void write_sample_rows(std::ofstream& csv, std::string_view run_id, std::string_view cell_id,
                              std::string_view mode, std::size_t batch_size,
                              const std::vector<std::int64_t>& samples)
{
    for (std::size_t i = 0; i < samples.size(); ++i) {
        csv << run_id << ',' << cell_id << ',' << mode << ',' << batch_size << ',' << i << ','
            << samples[i] << '\n';
    }
}

[[nodiscard]] inline bool check_resolution_gate(const std::vector<std::int64_t>& samples,
                                                std::size_t zero_tick_count,
                                                std::int64_t clock_resolution_ns)
{
    if (samples.empty()) {
        return false;
    }
    const std::int64_t p50 = sort_and_nearest_rank(samples, 0.50);
    const double zero_frac =
        static_cast<double>(zero_tick_count) / static_cast<double>(samples.size());
    return p50 >= 5 * clock_resolution_ns && zero_frac <= 0.01;
}

inline void run_batched_read(const CellSpec& spec, const CellFixture& fx,
                             const ValidationRecord& ref, const RunnerConfig& cfg,
                             std::size_t batch_size, std::vector<std::int64_t>& samples_out,
                             std::vector<BatchRecord>& batches_out, CellRunMeta& meta_out)
{
    using Clock = std::chrono::steady_clock;
    PriceLadder ladder;
    seed_ladder(ladder, fx.local_seed);

    auto invoke_read = [&](std::optional<Price>& out_price,
                           std::optional<AggregateQuantity>& out_depth) {
        if (spec.sub_variant == "lowest_price_empty" ||
            spec.sub_variant == "lowest_price_occupied") {
            auto p = ladder.lowestPrice();
            do_not_optimize(p);
            out_price = p;
        } else if (spec.sub_variant == "highest_price_empty" ||
                   spec.sub_variant == "highest_price_occupied") {
            auto p = ladder.highestPrice();
            do_not_optimize(p);
            out_price = p;
        } else {
            Price q = *fx.query_price;
            do_not_optimize(q);
            auto d = ladder.depthAt(q);
            do_not_optimize(d);
            out_depth = d;
        }
    };

    const std::size_t warmup_batches = std::max<std::size_t>(2U, cfg.warmup / batch_size + 2U);
    std::vector<std::int64_t> warmup_ns;
    warmup_ns.reserve(warmup_batches);
    const auto warmup_t0 = Clock::now();
    for (std::size_t w = 0; w < warmup_batches; ++w) {
        std::optional<Price> last_p;
        std::optional<AggregateQuantity> last_d;
        const auto t0 = Clock::now();
        for (std::size_t i = 0; i < batch_size; ++i) {
            invoke_read(last_p, last_d);
            compiler_barrier();
        }
        const auto t1 = Clock::now();
        warmup_ns.push_back(static_cast<std::int64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count()));
    }
    meta_out.warmup_wall_sec = elapsed_sec(warmup_t0, Clock::now());
    const auto [w1, w2] = compute_warmup_halves(warmup_ns);
    meta_out.warmup_first_half_median_ns = w1;
    meta_out.warmup_second_half_median_ns = w2;

    samples_out.clear();
    samples_out.reserve(cfg.batch_samples);
    const auto primary_t0 = Clock::now();
    for (std::size_t b = 0; b < cfg.batch_samples; ++b) {
        std::optional<Price> last_p;
        std::optional<AggregateQuantity> last_d;
        const auto t0 = Clock::now();
        for (std::size_t i = 0; i < batch_size; ++i) {
            invoke_read(last_p, last_d);
            compiler_barrier();
        }
        const auto t1 = Clock::now();
        const auto ns = static_cast<std::int64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count());
        samples_out.push_back(ns);

        const std::uint64_t obs_digest = digest_work_ladder_read(last_p, last_d);
        const bool ok = obs_digest == ref.expected_structural_work_digest;
        batches_out.push_back(BatchRecord{
            .cell_id = spec.meta.cell_id,
            .mode = "batched_mean",
            .batch_idx = b,
            .ops = batch_size,
            .total_elapsed_ns = ns,
            .digest_ok = ok,
            .counts_ok = true,
            .expected_work_digest = ref.expected_structural_work_digest,
            .observed_work_digest = obs_digest,
        });
        meta_out.batch_verifications_total += 1U;
        if (ok) {
            meta_out.batch_verifications_passed += 1U;
        }
    }
    meta_out.primary_wall_sec = elapsed_sec(primary_t0, Clock::now());
    meta_out.estimated_peak_batch_bytes =
        estimate_ladder_bytes(spec.meta.price_levels, spec.meta.total_orders);
}

inline void run_batched_ladder_insert(const CellSpec& spec, const CellFixture& fx,
                                      const ValidationRecord& ref, const RunnerConfig& cfg,
                                      std::size_t batch_size,
                                      std::vector<std::int64_t>& samples_out,
                                      std::vector<BatchRecord>& batches_out, CellRunMeta& meta_out)
{
    using Clock = std::chrono::steady_clock;
    const MeasuredCommandSpec& cmd = fx.commands[0];
    const Order incoming{
        .id = OrderId{static_cast<std::uint64_t>(fx.local_seed.size())},
        .price = cmd.price,
        .quantity = must_positive(cmd.quantity.value()),
        .side = cmd.side,
    };
    const bool is_new_level = spec.sub_variant == "insert_new_level";

    std::vector<PriceLadder> ladders(batch_size);
    auto seed_all = [&]() {
        for (PriceLadder& ladder : ladders) {
            ladder = PriceLadder{};
            seed_ladder(ladder, fx.local_seed);
        }
    };
    auto reset_in_place = [&]() {
        for (PriceLadder& ladder : ladders) {
            const Execution popped = spec.incoming_side == Side::buy
                                         ? ladder.matchHighestOrder(must_positive(1U))
                                         : ladder.matchLowestOrder(must_positive(1U));
            if (popped.price != incoming.price) {
                fail_stop();
            }
        }
    };

    seed_all();

    const std::size_t warmup_batches = 10U;
    std::vector<std::int64_t> warmup_ns;
    warmup_ns.reserve(warmup_batches);
    const auto warmup_t0 = Clock::now();
    for (std::size_t w = 0; w < warmup_batches; ++w) {
        const auto t0 = Clock::now();
        for (std::size_t i = 0; i < batch_size; ++i) {
            ladders[i].addRestingOrder(incoming);
            compiler_barrier();
        }
        const auto t1 = Clock::now();
        warmup_ns.push_back(static_cast<std::int64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count()));
        reset_in_place();
    }
    meta_out.warmup_wall_sec = elapsed_sec(warmup_t0, Clock::now());
    const auto [w1, w2] = compute_warmup_halves(warmup_ns);
    meta_out.warmup_first_half_median_ns = w1;
    meta_out.warmup_second_half_median_ns = w2;

    samples_out.clear();
    samples_out.reserve(cfg.batch_samples);
    const auto primary_t0 = Clock::now();
    for (std::size_t b = 0; b < cfg.batch_samples; ++b) {
        const auto t0 = Clock::now();
        for (std::size_t i = 0; i < batch_size; ++i) {
            ladders[i].addRestingOrder(incoming);
            compiler_barrier();
        }
        const auto t1 = Clock::now();
        const auto ns = static_cast<std::int64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count());
        samples_out.push_back(ns);

        const std::uint64_t depth_after = ladders[0].depthAt(cmd.price).value();
        const std::uint64_t obs_digest = digest_structural_work(
            true, 0ULL, 1U, {}, ref.expected_counts, {{cmd.price.raw(), depth_after}});
        const std::uint64_t expected_depth =
            is_new_level ? 1ULL : static_cast<std::uint64_t>(512U / spec.meta.price_levels + 1U);
        const auto last_snap = ladder_to_oracle_snapshot(ladders[batch_size - 1U], fx.ladder_side);
        const std::size_t last_orders = last_snap.bids.size() + last_snap.asks.size();
        const bool counts_ok = (depth_after == expected_depth) && (last_orders == 513U);
        const bool ok = (obs_digest == ref.expected_structural_work_digest) && counts_ok;
        batches_out.push_back(BatchRecord{
            .cell_id = spec.meta.cell_id,
            .mode = "batched_mean",
            .batch_idx = b,
            .ops = batch_size,
            .total_elapsed_ns = ns,
            .digest_ok = obs_digest == ref.expected_structural_work_digest,
            .counts_ok = counts_ok,
            .expected_work_digest = ref.expected_structural_work_digest,
            .observed_work_digest = obs_digest,
        });
        meta_out.batch_verifications_total += 1U;
        if (ok) {
            meta_out.batch_verifications_passed += 1U;
        }
        reset_in_place();
    }
    meta_out.primary_wall_sec = elapsed_sec(primary_t0, Clock::now());
    meta_out.estimated_peak_batch_bytes =
        static_cast<std::uint64_t>(batch_size) *
        estimate_ladder_bytes(spec.meta.price_levels, spec.meta.total_orders + 1U);
}

inline void run_batched_ladder_match(const CellSpec& spec, const CellFixture& fx,
                                     const ValidationRecord& ref, const RunnerConfig& cfg,
                                     std::size_t batch_size, std::vector<std::int64_t>& samples_out,
                                     std::vector<BatchRecord>& batches_out, CellRunMeta& meta_out)
{
    using Clock = std::chrono::steady_clock;
    const MeasuredCommandSpec& cmd = fx.commands[0];
    const PositiveQuantity req = must_positive(cmd.quantity.value());
    const bool is_partial = spec.sub_variant == "match_partial";
    const Side rest_side = opposite_side(spec.incoming_side);
    std::uint64_t reset_id = static_cast<std::uint64_t>(fx.local_seed.size());

    std::vector<PriceLadder> ladders(batch_size);
    auto seed_all = [&]() {
        for (PriceLadder& ladder : ladders) {
            ladder = PriceLadder{};
            seed_ladder(ladder, fx.local_seed);
        }
    };
    auto reset_non_partial = [&]() {
        for (PriceLadder& ladder : ladders) {
            ladder.addRestingOrder(Order{
                .id = OrderId{reset_id++},
                .price = cmd.price,
                .quantity = must_positive(1U),
                .side = rest_side,
            });
        }
    };

    const std::size_t warmup_batches = 10U;
    if (is_partial && (warmup_batches + cfg.batch_samples) >= kPartialFillFrontQty) {
        fail_stop();
    }

    seed_all();
    std::uint64_t hits_completed = 0ULL;
    std::vector<std::int64_t> warmup_ns;
    warmup_ns.reserve(warmup_batches);
    const auto warmup_t0 = Clock::now();
    for (std::size_t w = 0; w < warmup_batches; ++w) {
        const auto t0 = Clock::now();
        for (std::size_t i = 0; i < batch_size; ++i) {
            Execution ex = spec.incoming_side == Side::buy ? ladders[i].matchLowestOrder(req)
                                                           : ladders[i].matchHighestOrder(req);
            do_not_optimize(ex);
            compiler_barrier();
        }
        const auto t1 = Clock::now();
        warmup_ns.push_back(static_cast<std::int64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count()));
        if (is_partial) {
            hits_completed += 1ULL;
        } else {
            reset_non_partial();
        }
    }
    meta_out.warmup_wall_sec = elapsed_sec(warmup_t0, Clock::now());
    const auto [w1, w2] = compute_warmup_halves(warmup_ns);
    meta_out.warmup_first_half_median_ns = w1;
    meta_out.warmup_second_half_median_ns = w2;

    samples_out.clear();
    samples_out.reserve(cfg.batch_samples);
    const auto primary_t0 = Clock::now();
    for (std::size_t b = 0; b < cfg.batch_samples; ++b) {
        std::optional<Execution> first_exec;
        const auto t0 = Clock::now();
        for (std::size_t i = 0; i < batch_size; ++i) {
            Execution ex = spec.incoming_side == Side::buy ? ladders[i].matchLowestOrder(req)
                                                           : ladders[i].matchHighestOrder(req);
            do_not_optimize(ex);
            if (i == 0U) {
                first_exec = ex;
            }
            compiler_barrier();
        }
        const auto t1 = Clock::now();
        const auto ns = static_cast<std::int64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count());
        samples_out.push_back(ns);

        if (is_partial) {
            hits_completed += 1ULL;
        }
        std::uint64_t expected_digest = ref.expected_structural_work_digest;
        std::uint64_t obs_digest = 0ULL;
        bool counts_ok = false;
        if (first_exec.has_value()) {
            const std::uint64_t depth_after = ladders[0].depthAt(first_exec->price).value();
            const std::vector<OracleExecution> obs_ex_list{OracleExecution{
                .price = first_exec->price,
                .resting_order_id = first_exec->match.resting_order_id,
                .executed_quantity = first_exec->match.executed_quantity,
                .resting_remaining_quantity = first_exec->match.resting_remaining_quantity,
            }};
            obs_digest = digest_structural_work(true, 0ULL, 0U, obs_ex_list, ref.expected_counts,
                                                {{first_exec->price.raw(), depth_after}});
            if (is_partial) {
                const std::uint32_t expected_rem =
                    kPartialFillFrontQty - static_cast<std::uint32_t>(hits_completed);
                const std::uint64_t expected_depth =
                    static_cast<std::uint64_t>(expected_rem) +
                    static_cast<std::uint64_t>((512U / spec.meta.price_levels) - 1U);
                const std::vector<OracleExecution> exp_ex_list{OracleExecution{
                    .price = cmd.price,
                    .resting_order_id = OrderId{0U},
                    .executed_quantity = must_positive(1U),
                    .resting_remaining_quantity = Quantity{expected_rem},
                }};
                expected_digest =
                    digest_structural_work(true, 0ULL, 0U, exp_ex_list, ref.expected_counts,
                                           {{cmd.price.raw(), expected_depth}});
                counts_ok =
                    (first_exec->price == cmd.price) &&
                    (first_exec->match.executed_quantity.value() == 1U) &&
                    (first_exec->match.resting_remaining_quantity.value() == expected_rem) &&
                    (depth_after == expected_depth);
            } else {
                const std::uint64_t expected_depth =
                    spec.sub_variant == "match_last_order_removed"
                        ? 0ULL
                        : static_cast<std::uint64_t>((512U / spec.meta.price_levels) - 1U);
                counts_ok = (first_exec->price == cmd.price) &&
                            (first_exec->match.executed_quantity.value() == 1U) &&
                            (first_exec->match.resting_remaining_quantity == Quantity{0U}) &&
                            (depth_after == expected_depth);
            }
        }
        const bool digest_ok = obs_digest == expected_digest;
        const bool ok = digest_ok && counts_ok;
        batches_out.push_back(BatchRecord{
            .cell_id = spec.meta.cell_id,
            .mode = "batched_mean",
            .batch_idx = b,
            .ops = batch_size,
            .total_elapsed_ns = ns,
            .digest_ok = digest_ok,
            .counts_ok = counts_ok,
            .expected_work_digest = expected_digest,
            .observed_work_digest = obs_digest,
        });
        meta_out.batch_verifications_total += 1U;
        if (ok) {
            meta_out.batch_verifications_passed += 1U;
        }
        if (!is_partial) {
            reset_non_partial();
        }
    }
    meta_out.primary_wall_sec = elapsed_sec(primary_t0, Clock::now());
    meta_out.estimated_peak_batch_bytes =
        static_cast<std::uint64_t>(batch_size) *
        estimate_ladder_bytes(spec.meta.price_levels, spec.meta.total_orders);
}

inline void run_batched_recorder_clear(const CellSpec& spec, const CellFixture& fx,
                                       const ValidationRecord& ref, const RunnerConfig& cfg,
                                       std::size_t batch_size,
                                       std::vector<std::int64_t>& samples_out,
                                       std::vector<BatchRecord>& batches_out, CellRunMeta& meta_out)
{
    using Clock = std::chrono::steady_clock;
    RecordingEventSink proto;
    {
        EventPublisher publisher{proto};
        Exchange exchange{publisher};
        register_local_checked(exchange);
        prime_exchange(exchange, proto);
        seed_exchange(exchange, proto, fx.local_seed);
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
    }
    const auto [proto_priv, proto_pub] = count_sink_events(proto);

    std::vector<RecordingEventSink> sinks(batch_size);
    auto refill = [&]() {
        for (RecordingEventSink& s : sinks) {
            s = proto;
        }
    };

    const std::size_t warmup_batches = 8U;
    std::vector<std::int64_t> warmup_ns;
    warmup_ns.reserve(warmup_batches);
    const auto warmup_t0 = Clock::now();
    for (std::size_t w = 0; w < warmup_batches; ++w) {
        refill();
        const auto t0 = Clock::now();
        for (std::size_t i = 0; i < batch_size; ++i) {
            sinks[i].clear();
            auto* ptr = &sinks[i];
            do_not_optimize(ptr);
            compiler_barrier();
        }
        const auto t1 = Clock::now();
        warmup_ns.push_back(static_cast<std::int64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count()));
    }
    meta_out.warmup_wall_sec = elapsed_sec(warmup_t0, Clock::now());
    const auto [w1, w2] = compute_warmup_halves(warmup_ns);
    meta_out.warmup_first_half_median_ns = w1;
    meta_out.warmup_second_half_median_ns = w2;

    samples_out.clear();
    samples_out.reserve(cfg.batch_samples);
    const auto primary_t0 = Clock::now();
    for (std::size_t b = 0; b < cfg.batch_samples; ++b) {
        refill();
        const auto t0 = Clock::now();
        for (std::size_t i = 0; i < batch_size; ++i) {
            sinks[i].clear();
            auto* ptr = &sinks[i];
            do_not_optimize(ptr);
            compiler_barrier();
        }
        const auto t1 = Clock::now();
        const auto ns = static_cast<std::int64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count());
        samples_out.push_back(ns);

        const auto [post_priv, post_pub] = count_sink_events(sinks[0]);
        const std::uint64_t obs_digest =
            digest_work_clear(proto_priv, proto_pub, post_priv, post_pub);
        const bool ok = (obs_digest == ref.expected_structural_work_digest) &&
                        (sinks[batch_size - 1U].publicEvents().empty());
        batches_out.push_back(BatchRecord{
            .cell_id = spec.meta.cell_id,
            .mode = "batched_mean",
            .batch_idx = b,
            .ops = batch_size,
            .total_elapsed_ns = ns,
            .digest_ok = obs_digest == ref.expected_structural_work_digest,
            .counts_ok = sinks[batch_size - 1U].publicEvents().empty(),
            .expected_work_digest = ref.expected_structural_work_digest,
            .observed_work_digest = obs_digest,
        });
        meta_out.batch_verifications_total += 1U;
        if (ok) {
            meta_out.batch_verifications_passed += 1U;
        }
    }
    meta_out.primary_wall_sec = elapsed_sec(primary_t0, Clock::now());
    meta_out.estimated_peak_batch_bytes =
        static_cast<std::uint64_t>(batch_size) *
        (proto_priv * sizeof(DirectedPrivateEvent) + proto_pub * sizeof(PublicEvent));
}

inline void run_batched_rejection(const CellSpec& spec, const CellFixture& fx,
                                  const ValidationRecord& ref, const RunnerConfig& cfg,
                                  std::size_t batch_size, std::vector<std::int64_t>& samples_out,
                                  std::vector<BatchRecord>& batches_out, CellRunMeta& meta_out)
{
    using Clock = std::chrono::steady_clock;
    RecordingEventSink sink;
    EventPublisher publisher{sink};
    Exchange exchange{publisher};
    register_local_checked(exchange);
    prime_exchange(exchange, sink);
    seed_exchange(exchange, sink, fx.local_seed);

    const MeasuredCommandSpec& cmd = fx.commands[0];
    const NewOrderRequest req{
        .instrument_id = cmd.instrument_id,
        .side = cmd.side,
        .price = cmd.price,
        .quantity = cmd.quantity,
    };

    // Warm sink private_events_ capacity to hold batch_size rejections without reallocating.
    for (std::size_t i = 0; i < batch_size; ++i) {
        auto r = exchange.newOrder(cmd.participant_id, req);
        do_not_optimize(r);
    }
    sink.clear();

    const std::size_t warmup_batches = 8U;
    std::vector<std::int64_t> warmup_ns;
    warmup_ns.reserve(warmup_batches);
    const auto warmup_t0 = Clock::now();
    for (std::size_t w = 0; w < warmup_batches; ++w) {
        const auto t0 = Clock::now();
        for (std::size_t i = 0; i < batch_size; ++i) {
            auto r = exchange.newOrder(cmd.participant_id, req);
            do_not_optimize(r);
            compiler_barrier();
        }
        const auto t1 = Clock::now();
        warmup_ns.push_back(static_cast<std::int64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count()));
        sink.clear();
    }
    meta_out.warmup_wall_sec = elapsed_sec(warmup_t0, Clock::now());
    const auto [w1, w2] = compute_warmup_halves(warmup_ns);
    meta_out.warmup_first_half_median_ns = w1;
    meta_out.warmup_second_half_median_ns = w2;

    samples_out.clear();
    samples_out.reserve(cfg.batch_samples);
    const RejectReason expected_reason = spec.sub_variant == "reject_unknown_instrument"
                                             ? RejectReason::unknown_instrument
                                             : RejectReason::zero_quantity;
    const auto primary_t0 = Clock::now();
    for (std::size_t b = 0; b < cfg.batch_samples; ++b) {
        bool all_rejected = true;
        std::optional<RejectReason> last_reason;
        const auto t0 = Clock::now();
        for (std::size_t i = 0; i < batch_size; ++i) {
            auto r = exchange.newOrder(cmd.participant_id, req);
            do_not_optimize(r);
            if (r.has_value() || r.error() != expected_reason) {
                all_rejected = false;
            } else {
                last_reason = r.error();
            }
            compiler_barrier();
        }
        const auto t1 = Clock::now();
        const auto ns = static_cast<std::int64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count());
        samples_out.push_back(ns);

        const auto [priv, pub] = count_sink_events(sink);
        const bool counts_ok = all_rejected && priv == batch_size && pub == 0U;
        const auto snap = exchange.snapshot(kLocalInstrument);
        const std::uint64_t obs_snap_digest =
            snap.has_value() ? digest_snapshot(to_oracle_snapshot(*snap)) : 0ULL;
        const bool snap_ok = snap.has_value() && obs_snap_digest == ref.expected_snapshot_digest;
        const std::uint64_t expected_batch_digest =
            digest_structural_work(false, static_cast<std::uint64_t>(expected_reason), 0U, {},
                                   WorkCounts{
                                       .rejections = batch_size,
                                       .private_events = batch_size,
                                       .submissions = batch_size,
                                   },
                                   {{0, ref.expected_snapshot_digest}});
        const std::uint64_t obs_batch_digest = digest_structural_work(
            !all_rejected,
            last_reason.has_value() ? static_cast<std::uint64_t>(*last_reason) : 99ULL, 0U, {},
            WorkCounts{
                .rejections = all_rejected ? priv : 0U,
                .private_events = priv,
                .public_events = pub,
                .submissions = batch_size,
            },
            {{0, obs_snap_digest}});
        const bool digest_ok = snap_ok && (obs_batch_digest == expected_batch_digest);
        const bool ok = counts_ok && digest_ok;
        batches_out.push_back(BatchRecord{
            .cell_id = spec.meta.cell_id,
            .mode = "batched_mean",
            .batch_idx = b,
            .ops = batch_size,
            .total_elapsed_ns = ns,
            .digest_ok = digest_ok,
            .counts_ok = counts_ok,
            .expected_work_digest = expected_batch_digest,
            .observed_work_digest = obs_batch_digest,
        });
        meta_out.batch_verifications_total += 1U;
        if (ok) {
            meta_out.batch_verifications_passed += 1U;
        }
        sink.clear();
    }
    meta_out.primary_wall_sec = elapsed_sec(primary_t0, Clock::now());
    meta_out.estimated_peak_batch_bytes =
        estimate_exchange_bytes(spec.meta.price_levels, spec.meta.total_orders, 0U) +
        static_cast<std::uint64_t>(batch_size) * sizeof(DirectedPrivateEvent);
}

inline void run_sustained(const CellSpec& spec, const CellFixture& fx, const ValidationRecord& ref,
                          const RunnerConfig& cfg, std::vector<std::int64_t>& samples_out,
                          std::vector<BatchRecord>& batches_out, CellRunMeta& meta_out)
{
    using Clock = std::chrono::steady_clock;
    RecordingEventSink sink;
    EventPublisher publisher{sink};
    Exchange exchange{publisher};
    register_local_checked(exchange);
    prime_exchange(exchange, sink);

    // Warm up and measure single cycle duration to size batches >= sustained_seconds.
    const auto warmup_t0 = Clock::now();
    std::uint64_t warmup_digest = 0;
    for (std::size_t i = 0; i < 20U; ++i) {
        (void)execute_sustained_cycle(exchange, sink, fx.commands, warmup_digest);
    }
    const auto probe_t0 = Clock::now();
    for (std::size_t i = 0; i < 50U; ++i) {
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
    }
    const auto probe_t1 = Clock::now();
    meta_out.warmup_wall_sec = elapsed_sec(warmup_t0, probe_t1);
    const double probe_ns = static_cast<double>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(probe_t1 - probe_t0).count());
    const double est_cycle_ns = std::max(1000.0, probe_ns / 50.0);
    const std::uint64_t cycles_per_batch = std::max<std::uint64_t>(
        10U, static_cast<std::uint64_t>(std::ceil((cfg.sustained_seconds * 1e9) / est_cycle_ns)));

    SustainedMetrics sm;
    samples_out.clear();
    samples_out.reserve(cfg.sustained_batches);
    meta_out.batch_size = static_cast<std::size_t>(cycles_per_batch);

    const auto primary_t0 = Clock::now();
    for (std::size_t b = 0; b < cfg.sustained_batches; ++b) {
        std::uint64_t pre_digest = 0;
        const WorkCounts pre_counts =
            execute_sustained_cycle(exchange, sink, fx.commands, pre_digest);
        const bool pre_ok = pre_counts == ref.expected_counts;

        const auto t0 = Clock::now();
        for (std::uint64_t c = 0; c < cycles_per_batch; ++c) {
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
            compiler_barrier();
        }
        const auto t1 = Clock::now();
        const auto elapsed_ns = static_cast<std::int64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count());
        samples_out.push_back(elapsed_ns);

        const auto post_snap = exchange.snapshot(kLocalInstrument);
        const bool empty_ok =
            post_snap.has_value() && post_snap->bids.empty() && post_snap->asks.empty();
        std::uint64_t post_digest = 0;
        const WorkCounts post_counts =
            execute_sustained_cycle(exchange, sink, fx.commands, post_digest);
        const std::uint64_t obs_structural_digest =
            digest_structural_sustained(post_counts, empty_ok);
        const bool counts_ok = pre_ok && (post_counts == ref.expected_counts) && empty_ok;
        const bool digest_ok = obs_structural_digest == ref.expected_structural_work_digest;
        const bool ok = counts_ok && digest_ok;

        const double sec = static_cast<double>(elapsed_ns) / 1e9;
        SustainedBatchMetric bm;
        bm.batch_idx = b;
        bm.cycles = cycles_per_batch;
        bm.submissions = cycles_per_batch * 66ULL;
        bm.executions = cycles_per_batch * 64ULL;
        bm.fills = cycles_per_batch * 128ULL;
        bm.trades = cycles_per_batch * 64ULL;
        bm.depth_updates = cycles_per_batch * 72ULL;
        bm.private_events = cycles_per_batch * 128ULL;
        bm.public_events = cycles_per_batch * 136ULL;
        bm.batch_elapsed_ns = elapsed_ns;
        bm.submissions_per_sec = sec > 0.0 ? static_cast<double>(bm.submissions) / sec : 0.0;
        bm.executions_per_sec = sec > 0.0 ? static_cast<double>(bm.executions) / sec : 0.0;
        bm.ns_per_cycle = static_cast<double>(elapsed_ns) / static_cast<double>(cycles_per_batch);
        sm.batches.push_back(bm);

        sm.cycles += bm.cycles;
        sm.submissions += bm.submissions;
        sm.executions += bm.executions;
        sm.fills += bm.fills;
        sm.trades += bm.trades;
        sm.depth_updates += bm.depth_updates;
        sm.private_events += bm.private_events;
        sm.public_events += bm.public_events;

        batches_out.push_back(BatchRecord{
            .cell_id = spec.meta.cell_id,
            .mode = "sustained",
            .batch_idx = b,
            .ops = static_cast<std::size_t>(cycles_per_batch),
            .total_elapsed_ns = elapsed_ns,
            .digest_ok = digest_ok,
            .counts_ok = counts_ok,
            .expected_work_digest = ref.expected_structural_work_digest,
            .observed_work_digest = obs_structural_digest,
        });
        meta_out.batch_verifications_total += 1U;
        if (ok) {
            meta_out.batch_verifications_passed += 1U;
        }
    }
    meta_out.primary_wall_sec = elapsed_sec(primary_t0, Clock::now());

    std::int64_t total_ns = 0;
    for (const auto& bm : sm.batches) {
        total_ns += bm.batch_elapsed_ns;
    }
    const double total_sec = static_cast<double>(total_ns) / 1e9;
    sm.submissions_per_sec =
        total_sec > 0.0 ? static_cast<double>(sm.submissions) / total_sec : 0.0;
    sm.executions_per_sec = total_sec > 0.0 ? static_cast<double>(sm.executions) / total_sec : 0.0;
    sm.ns_per_cycle =
        sm.cycles > 0ULL ? static_cast<double>(total_ns) / static_cast<double>(sm.cycles) : 0.0;
    meta_out.sustained_metrics = sm;
    meta_out.estimated_peak_batch_bytes = estimate_exchange_bytes(4U, 32U, 0U);
}

inline void run_single_op_and_optional_companion(
    const CellSpec& spec, const CellFixture& fx, const ValidationRecord& ref,
    const RunnerConfig& cfg, std::int64_t clock_resolution_ns,
    std::vector<std::int64_t>& samples_out, std::vector<std::int64_t>& companion_samples_out,
    std::vector<BatchRecord>& batches_out, CellRunMeta& meta_out)
{
    using Clock = std::chrono::steady_clock;
    const std::size_t target_samples =
        (spec.kind == CellKind::q2_sweep && cfg.sweep_samples.has_value()) ? *cfg.sweep_samples
                                                                           : cfg.samples;
    samples_out.clear();
    samples_out.reserve(target_samples);
    companion_samples_out.clear();

    const bool is_book_insert_new = spec.kind == CellKind::q1_insert &&
                                    spec.meta.boundary == BoundaryKind::book &&
                                    spec.sub_variant == "insert_new_level";
    const bool is_book_insert_exist = spec.kind == CellKind::q1_insert &&
                                      spec.meta.boundary == BoundaryKind::book &&
                                      spec.sub_variant == "insert_existing_level";
    const bool is_ex_insert_new = spec.kind == CellKind::q1_insert &&
                                  spec.meta.boundary == BoundaryKind::exchange &&
                                  spec.sub_variant == "insert_new_level";
    const bool is_ex_insert_exist = spec.kind == CellKind::q1_insert &&
                                    spec.meta.boundary == BoundaryKind::exchange &&
                                    spec.sub_variant == "insert_existing_level";
    const bool is_book_match_partial = spec.kind == CellKind::q1_match_state &&
                                       spec.meta.boundary == BoundaryKind::book &&
                                       spec.sub_variant == "match_partial";
    const bool is_book_match_readd = spec.kind == CellKind::q1_match_state &&
                                     spec.meta.boundary == BoundaryKind::book &&
                                     spec.sub_variant != "match_partial";
    const bool is_ex_match_partial = spec.kind == CellKind::q1_match_state &&
                                     spec.meta.boundary == BoundaryKind::exchange &&
                                     spec.sub_variant == "match_partial";
    const bool is_ex_match_readd = spec.kind == CellKind::q1_match_state &&
                                   spec.meta.boundary == BoundaryKind::exchange &&
                                   spec.sub_variant != "match_partial";

    std::uint64_t total_elapsed_ns = 0;
    bool counts_ok = true;
    std::uint64_t obs_digest = 0ULL;
    std::uint64_t expected_digest = ref.expected_structural_work_digest;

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

        auto measure_one = [&]() -> std::int64_t {
            if (!spec.is_destroy) {
                if (is_exchange) {
                    const auto t0 = Clock::now();
                    auto snap = exchange.snapshot(kLocalInstrument);
                    if (snap.has_value()) {
                        auto* bptr = snap->bids.data();
                        auto* aptr = snap->asks.data();
                        const std::size_t bsz = snap->bids.size();
                        const std::size_t asz = snap->asks.size();
                        do_not_optimize(bptr);
                        do_not_optimize(aptr);
                        do_not_optimize(bsz);
                        do_not_optimize(asz);
                    }
                    const auto t1 = Clock::now();
                    return static_cast<std::int64_t>(
                        std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count());
                }
                const auto t0 = Clock::now();
                auto snap = book.snapshot();
                auto* bptr = snap.bids.data();
                auto* aptr = snap.asks.data();
                const std::size_t bsz = snap.bids.size();
                const std::size_t asz = snap.asks.size();
                do_not_optimize(bptr);
                do_not_optimize(aptr);
                do_not_optimize(bsz);
                do_not_optimize(asz);
                const auto t1 = Clock::now();
                return static_cast<std::int64_t>(
                    std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count());
            }
            std::optional<BookSnapshot> snap = is_exchange
                                                   ? exchange.snapshot(kLocalInstrument)
                                                   : std::optional<BookSnapshot>(book.snapshot());
            if (snap.has_value()) {
                auto* bptr = snap->bids.data();
                auto* aptr = snap->asks.data();
                do_not_optimize(bptr);
                do_not_optimize(aptr);
            }
            const auto t0 = Clock::now();
            compiler_barrier();
            snap.reset();
            compiler_barrier();
            const auto t1 = Clock::now();
            return static_cast<std::int64_t>(
                std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count());
        };

        std::vector<std::int64_t> warmup_ns;
        warmup_ns.reserve(cfg.warmup);
        const auto warmup_t0 = Clock::now();
        for (std::size_t i = 0; i < cfg.warmup; ++i) {
            warmup_ns.push_back(measure_one());
        }
        meta_out.warmup_wall_sec = elapsed_sec(warmup_t0, Clock::now());
        const auto [w1, w2] = compute_warmup_halves(warmup_ns);
        meta_out.warmup_first_half_median_ns = w1;
        meta_out.warmup_second_half_median_ns = w2;

        const auto primary_t0 = Clock::now();
        for (std::size_t i = 0; i < target_samples; ++i) {
            const std::int64_t ns = measure_one();
            samples_out.push_back(ns);
            total_elapsed_ns += static_cast<std::uint64_t>(std::max<std::int64_t>(0, ns));
        }
        meta_out.primary_wall_sec = elapsed_sec(primary_t0, Clock::now());

        const auto snap = is_exchange ? exchange.snapshot(kLocalInstrument)
                                      : std::optional<BookSnapshot>(book.snapshot());
        expected_digest = ref.expected_snapshot_digest;
        if (snap.has_value()) {
            obs_digest = digest_snapshot(to_oracle_snapshot(*snap));
            counts_ok = (snap->bids.size() + snap->asks.size()) == spec.meta.total_orders;
        } else {
            obs_digest = 0ULL;
            counts_ok = false;
        }
        meta_out.estimated_peak_batch_bytes =
            estimate_ladder_bytes(spec.meta.price_levels, spec.meta.total_orders) +
            spec.meta.payload_bytes;

        // Companion batch fallback if resolution gate fails.
        std::size_t zt = 0;
        for (const std::int64_t v : samples_out) {
            if (v == 0) {
                zt += 1U;
            }
        }
        if (cfg.companion_batches && !check_resolution_gate(samples_out, zt, clock_resolution_ns)) {
            const auto companion_t0 = Clock::now();
            constexpr std::size_t kCompB = 64U;
            meta_out.companion_batch_size = kCompB;
            companion_samples_out.reserve(cfg.batch_samples);
            std::vector<std::optional<BookSnapshot>> slots(kCompB);
            for (std::size_t b = 0; b < cfg.batch_samples; ++b) {
                if (!spec.is_destroy) {
                    const auto t0 = Clock::now();
                    for (std::size_t i = 0; i < kCompB; ++i) {
                        auto maybe_snap = is_exchange
                                              ? exchange.snapshot(kLocalInstrument)
                                              : std::optional<BookSnapshot>(book.snapshot());
                        if (maybe_snap.has_value()) {
                            auto* bptr = maybe_snap->bids.data();
                            auto* aptr = maybe_snap->asks.data();
                            do_not_optimize(bptr);
                            do_not_optimize(aptr);
                        }
                        slots[i] = std::move(maybe_snap);
                        compiler_barrier();
                    }
                    const auto t1 = Clock::now();
                    companion_samples_out.push_back(static_cast<std::int64_t>(
                        std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count()));
                    const auto& first_slot = slots[0];
                    if (!first_slot.has_value() ||
                        (first_slot->bids.size() + first_slot->asks.size()) !=
                            spec.meta.total_orders) {
                        counts_ok = false;
                    }
                    for (auto& s : slots) {
                        s.reset();
                    }
                } else {
                    for (std::size_t i = 0; i < kCompB; ++i) {
                        auto maybe_snap = is_exchange
                                              ? exchange.snapshot(kLocalInstrument)
                                              : std::optional<BookSnapshot>(book.snapshot());
                        if (maybe_snap.has_value()) {
                            auto* bptr = maybe_snap->bids.data();
                            auto* aptr = maybe_snap->asks.data();
                            do_not_optimize(bptr);
                            do_not_optimize(aptr);
                        }
                        slots[i] = std::move(maybe_snap);
                    }
                    const auto t0 = Clock::now();
                    for (std::size_t i = 0; i < kCompB; ++i) {
                        slots[i].reset();
                        compiler_barrier();
                    }
                    const auto t1 = Clock::now();
                    companion_samples_out.push_back(static_cast<std::int64_t>(
                        std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count()));
                }
            }
            meta_out.companion_wall_sec = elapsed_sec(companion_t0, Clock::now());
            meta_out.estimated_peak_batch_bytes +=
                static_cast<std::uint64_t>(kCompB) * spec.meta.payload_bytes;
        }
    } else if (spec.meta.boundary == BoundaryKind::book) {
        const MeasuredCommandSpec& cmd = fx.commands[0];
        const bool is_prior = spec.kind == CellKind::q3_prior_h;
        const bool is_grow = spec.kind == CellKind::q3_grow_warm && spec.is_growing;
        const bool is_sweep_like =
            spec.kind == CellKind::q2_sweep || spec.kind == CellKind::q3_grow_warm;
        if (is_book_match_partial &&
            (cfg.warmup + target_samples + cfg.batch_samples * 64U + 16U) >= kPartialFillFrontQty) {
            fail_stop();
        }

        OrderBook book;
        MatchResult scratch{
            .incoming_order_id = OrderId{0U},
            .incoming_remaining_quantity = Quantity{0U},
            .executions = {},
        };
        MatchResult result{
            .incoming_order_id = OrderId{0U},
            .incoming_remaining_quantity = Quantity{0U},
            .executions = {},
        };
        if (is_prior) {
            result.executions.reserve(64U);
            meta_out.observable_capacity_before = result.executions.capacity();
        } else if (spec.kind == CellKind::q3_grow_warm && !is_grow) {
            result.executions.reserve(64U);
            meta_out.observable_capacity_before = result.executions.capacity();
        } else if (is_grow) {
            meta_out.observable_capacity_before = 0ULL;
        }

        seed_book(book, fx.local_seed, scratch);
        std::uint64_t next_id = fx.local_seed.size();
        std::uint64_t partial_hits = 0ULL;

        auto reset_after_op = [&]() {
            if (is_book_insert_new || is_book_insert_exist || is_book_match_readd || is_prior) {
                book.newOrder(
                    Order{
                        .id = OrderId{next_id++},
                        .price = cmd.price,
                        .quantity = must_positive(1U),
                        .side = opposite_side(cmd.side),
                    },
                    scratch);
            } else if (is_sweep_like) {
                reset_sweep_in_place_book(book, spec, fx, scratch, next_id);
            }
        };

        auto check_book_result = [&](const MatchResult& res) {
            if (res.executions.size() != ref.expected_counts.executions ||
                res.incoming_remaining_quantity.value() != ref.expected_counts.incoming_remaining) {
                counts_ok = false;
            }
        };

        auto measure_book_op = [&](bool is_last_sample, bool count_partial) -> std::int64_t {
            if (is_prior) {
                if (spec.meta.prior_history_len > 0U) {
                    populate_prior_executions(result.executions, spec.meta.prior_history_len);
                } else {
                    result.executions.clear();
                }
            }
            const Order order{
                .id = OrderId{next_id++},
                .price = cmd.price,
                .quantity = must_positive(cmd.quantity.value()),
                .side = cmd.side,
            };
            MatchResult* active_res = &result;
            MatchResult fresh{
                .incoming_order_id = OrderId{0U},
                .incoming_remaining_quantity = Quantity{0U},
                .executions = {},
            };
            if (is_grow) {
                active_res = &fresh;
            }
            const auto t0 = Clock::now();
            book.newOrder(order, *active_res);
            const std::size_t n_exec = active_res->executions.size();
            const auto rem = active_res->incoming_remaining_quantity;
            do_not_optimize(n_exec);
            do_not_optimize(rem);
            const auto t1 = Clock::now();
            if (is_prior || spec.kind == CellKind::q3_grow_warm) {
                meta_out.observable_capacity_after = active_res->executions.capacity();
            }
            if (count_partial && is_book_match_partial) {
                partial_hits += 1ULL;
            }
            check_book_result(*active_res);
            if (is_last_sample) {
                const OracleSnapshot obs_snap = to_oracle_snapshot(book.snapshot());
                const auto obs_execs = to_oracle_executions(active_res->executions);
                const WorkCounts obs_counts{
                    .executions = active_res->executions.size(),
                    .same_side_depth_keys =
                        active_res->incoming_remaining_quantity > Quantity{0U} ? 1U : 0U,
                    .submissions = 1U,
                    .incoming_remaining = active_res->incoming_remaining_quantity.value(),
                };
                obs_digest = digest_structural_work(
                    true, 0ULL, active_res->incoming_remaining_quantity.value(), obs_execs,
                    obs_counts,
                    collect_affected_depths(obs_snap, cmd.side, cmd.price, obs_execs,
                                            active_res->incoming_remaining_quantity.value()));
                if (is_book_match_partial) {
                    const std::uint32_t expected_rem =
                        kPartialFillFrontQty - static_cast<std::uint32_t>(partial_hits);
                    const std::uint64_t expected_depth =
                        static_cast<std::uint64_t>(expected_rem) +
                        static_cast<std::uint64_t>((512U / spec.meta.price_levels) - 1U);
                    const std::vector<OracleExecution> exp_ex{OracleExecution{
                        .price = cmd.price,
                        .resting_order_id = OrderId{0U},
                        .executed_quantity = must_positive(1U),
                        .resting_remaining_quantity = Quantity{expected_rem},
                    }};
                    expected_digest =
                        digest_structural_work(true, 0ULL, 0U, exp_ex, ref.expected_counts,
                                               {{cmd.price.raw(), expected_depth}});
                }
            }
            reset_after_op();
            return static_cast<std::int64_t>(
                std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count());
        };

        if (!is_grow) {
            std::vector<std::int64_t> warmup_ns;
            warmup_ns.reserve(cfg.warmup);
            const auto warmup_t0 = Clock::now();
            for (std::size_t i = 0; i < cfg.warmup; ++i) {
                warmup_ns.push_back(measure_book_op(false, true));
            }
            meta_out.warmup_wall_sec = elapsed_sec(warmup_t0, Clock::now());
            const auto [w1, w2] = compute_warmup_halves(warmup_ns);
            meta_out.warmup_first_half_median_ns = w1;
            meta_out.warmup_second_half_median_ns = w2;
        }

        const auto primary_t0 = Clock::now();
        for (std::size_t i = 0; i < target_samples; ++i) {
            const std::int64_t ns = measure_book_op(i + 1U == target_samples, true);
            samples_out.push_back(ns);
            total_elapsed_ns += static_cast<std::uint64_t>(std::max<std::int64_t>(0, ns));
        }
        meta_out.primary_wall_sec = elapsed_sec(primary_t0, Clock::now());

        if (is_prior && (meta_out.observable_capacity_before != 64ULL ||
                         meta_out.observable_capacity_after != 64ULL)) {
            counts_ok = false;
        }
        const BookSnapshot final_snap = book.snapshot();
        if ((final_snap.bids.size() + final_snap.asks.size()) != spec.meta.total_orders) {
            counts_ok = false;
        }
        meta_out.estimated_peak_batch_bytes =
            estimate_ladder_bytes(spec.meta.price_levels, spec.meta.total_orders);

        std::size_t zt = 0;
        for (const std::int64_t v : samples_out) {
            if (v == 0) {
                zt += 1U;
            }
        }
        if (cfg.companion_batches && !check_resolution_gate(samples_out, zt, clock_resolution_ns)) {
            const auto companion_t0 = Clock::now();
            constexpr std::size_t kCompB = 64U;
            meta_out.companion_batch_size = kCompB;
            companion_samples_out.reserve(cfg.batch_samples);
            std::vector<OrderBook> books(kCompB);
            std::vector<MatchResult> results;
            results.reserve(kCompB);
            for (std::size_t i = 0; i < kCompB; ++i) {
                results.push_back(MatchResult{
                    .incoming_order_id = OrderId{0U},
                    .incoming_remaining_quantity = Quantity{0U},
                    .executions = {},
                });
                if (is_prior || (spec.kind == CellKind::q3_grow_warm && !is_grow)) {
                    results[i].executions.reserve(64U);
                }
            }
            auto reseed_books = [&]() {
                for (std::size_t i = 0; i < kCompB; ++i) {
                    books[i] = OrderBook{};
                    seed_book(books[i], fx.local_seed, scratch);
                    if (is_prior && spec.meta.prior_history_len > 0U) {
                        populate_prior_executions(results[i].executions,
                                                  spec.meta.prior_history_len);
                    } else if (is_grow) {
                        results[i].executions = ExecutionList{};
                    }
                }
            };
            const Order order{
                .id = OrderId{static_cast<std::uint64_t>(fx.local_seed.size())},
                .price = cmd.price,
                .quantity = must_positive(cmd.quantity.value()),
                .side = cmd.side,
            };
            for (std::size_t b = 0; b < cfg.batch_samples; ++b) {
                reseed_books();
                const auto t0 = Clock::now();
                for (std::size_t i = 0; i < kCompB; ++i) {
                    books[i].newOrder(order, results[i]);
                    const std::size_t n_exec = results[i].executions.size();
                    do_not_optimize(n_exec);
                    compiler_barrier();
                }
                const auto t1 = Clock::now();
                companion_samples_out.push_back(static_cast<std::int64_t>(
                    std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count()));
                check_book_result(results[0]);
            }
            meta_out.companion_wall_sec = elapsed_sec(companion_t0, Clock::now());
            meta_out.estimated_peak_batch_bytes =
                static_cast<std::uint64_t>(kCompB) *
                estimate_ladder_bytes(spec.meta.price_levels, spec.meta.total_orders);
        }
    } else {
        // Exchange single_op (q1_insert, q1_match_state, q2_sweep, q3_grow_warm, q4_routing).
        const MeasuredCommandSpec& cmd = fx.commands[0];
        const bool is_grow = spec.kind == CellKind::q3_grow_warm && spec.is_growing;
        const bool is_sweep_like =
            spec.kind == CellKind::q2_sweep || spec.kind == CellKind::q3_grow_warm;
        const bool is_routing_partial =
            spec.kind == CellKind::q4_routing && spec.sub_variant == "routing_partial_hit";
        const bool is_routing_sweep =
            spec.kind == CellKind::q4_routing && spec.sub_variant == "routing_sweep_residual";
        const bool rebuild_each = is_grow;
        const bool is_partial_persistent = is_ex_match_partial || is_routing_partial;

        if (is_partial_persistent) {
            const std::uint32_t cap =
                is_routing_partial ? kRoutingPartialFrontQty : kPartialFillFrontQty;
            const std::size_t max_hits =
                cfg.warmup + target_samples + cfg.batch_samples * 64U + 16U;
            if (max_hits >= cap) {
                fail_stop();
            }
        }

        // Holder for steady-state single Exchange.
        std::optional<RecordingEventSink> sink;
        std::optional<EventPublisher> publisher;
        std::optional<Exchange> exchange;
        std::uint64_t first_incoming_seen = 0ULL;
        std::uint64_t last_incoming_seen = 0ULL;
        bool saw_incoming = false;
        std::uint64_t partial_hits = 0ULL;

        auto build_exchange = [&]() {
            exchange.reset();
            publisher.reset();
            sink.emplace();
            publisher.emplace(*sink);
            exchange.emplace(*publisher);
            register_local_checked(*exchange);
            if (spec.kind == CellKind::q4_routing) {
                register_remote_checked(*exchange);
            }
            if (!is_grow) {
                prime_exchange(*exchange, *sink);
            }
            seed_exchange(*exchange, *sink, fx.local_seed);
            if (!fx.remote_seed.empty()) {
                seed_exchange(*exchange, *sink, fx.remote_seed);
            }
        };

        meta_out.id_history.local_seed_start = is_grow ? 0ULL : kPrimingIdsConsumed;
        meta_out.id_history.local_seed_count = fx.local_seed.size();
        meta_out.id_history.remote_seed_start =
            meta_out.id_history.local_seed_start + fx.local_seed.size();
        meta_out.id_history.remote_seed_count = fx.remote_seed.size();
        if (!rebuild_each) {
            build_exchange();
        }

        const NewOrderRequest req{
            .instrument_id = cmd.instrument_id,
            .side = cmd.side,
            .price = cmd.price,
            .quantity = cmd.quantity,
        };

        auto reset_after_op = [&]() {
            if (is_ex_insert_new || is_ex_insert_exist || is_ex_match_readd) {
                const ParticipantId reset_pid = (is_ex_insert_new || is_ex_insert_exist)
                                                    ? taker_participant(1U)
                                                    : maker_participant(0U);
                const auto r = exchange->newOrder(reset_pid, NewOrderRequest{
                                                                 .instrument_id = kLocalInstrument,
                                                                 .side = opposite_side(cmd.side),
                                                                 .price = cmd.price,
                                                                 .quantity = Quantity{1U},
                                                             });
                if (!r.has_value()) {
                    fail_stop();
                }
                sink->clear();
            } else if (is_sweep_like || is_routing_sweep) {
                reset_sweep_in_place_exchange(*exchange, *sink, spec, fx);
            } else if (is_partial_persistent) {
                sink->clear();
            }
        };

        auto measure_ex_op = [&](bool record_id, bool is_last_sample) -> std::int64_t {
            if (rebuild_each) {
                build_exchange();
            }
            const auto t0 = Clock::now();
            auto res = exchange->newOrder(cmd.participant_id, req);
            do_not_optimize(res);
            const auto t1 = Clock::now();
            if (!res.has_value()) {
                fail_stop();
            }
            if (is_partial_persistent) {
                partial_hits += 1ULL;
            }
            if (record_id) {
                if (!saw_incoming) {
                    first_incoming_seen = res->value();
                    saw_incoming = true;
                }
                last_incoming_seen = res->value();
            }
            if (sink->publicEvents().size() != ref.expected_counts.public_events) {
                counts_ok = false;
            }
            if (is_last_sample) {
                const SinkEventSummary summary = summarize_sink(*sink);
                const auto snap = exchange->snapshot(kLocalInstrument);
                if (!snap.has_value()) {
                    counts_ok = false;
                } else {
                    const OracleSnapshot obs_snap = to_oracle_snapshot(*snap);
                    const auto obs_execs =
                        extract_executions_from_sink(*sink, cmd.participant_id, *res);
                    std::uint32_t exec_sum = 0;
                    for (const OracleExecution& ex : obs_execs) {
                        exec_sum += ex.executed_quantity.value();
                    }
                    const std::uint32_t rem =
                        exec_sum <= cmd.quantity.value() ? cmd.quantity.value() - exec_sum : 0U;
                    const WorkCounts obs_counts{
                        .executions = summary.trades,
                        .fills = summary.fills,
                        .trades = summary.trades,
                        .depth_updates = summary.depth_updates,
                        .rejections = summary.rejections,
                        .private_events = summary.private_events,
                        .public_events = summary.public_events,
                        .same_side_depth_keys = rem > 0U ? 1U : 0U,
                        .submissions = 1U,
                        .ids_consumed = 1U,
                        .incoming_remaining = rem,
                    };
                    if (obs_counts != ref.expected_counts) {
                        counts_ok = false;
                    }
                    obs_digest = digest_structural_work(
                        true, 0ULL, rem, obs_execs, obs_counts,
                        collect_affected_depths(obs_snap, cmd.side, cmd.price, obs_execs, rem));
                    if (is_partial_persistent) {
                        const std::uint32_t cap =
                            is_routing_partial ? kRoutingPartialFrontQty : kPartialFillFrontQty;
                        const std::uint32_t expected_rem =
                            cap - static_cast<std::uint32_t>(partial_hits);
                        const std::uint64_t expected_depth =
                            static_cast<std::uint64_t>(expected_rem) +
                            static_cast<std::uint64_t>((512U / spec.meta.price_levels) - 1U);
                        const std::vector<OracleExecution> exp_ex{OracleExecution{
                            .price = cmd.price,
                            .resting_order_id = OrderId{0U},
                            .executed_quantity = must_positive(1U),
                            .resting_remaining_quantity = Quantity{expected_rem},
                        }};
                        expected_digest =
                            digest_structural_work(true, 0ULL, 0U, exp_ex, ref.expected_counts,
                                                   {{cmd.price.raw(), expected_depth}});
                    }
                }
            }
            if (!rebuild_each) {
                reset_after_op();
            }
            return static_cast<std::int64_t>(
                std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count());
        };

        if (!is_grow) {
            std::vector<std::int64_t> warmup_ns;
            warmup_ns.reserve(cfg.warmup);
            const auto warmup_t0 = Clock::now();
            for (std::size_t i = 0; i < cfg.warmup; ++i) {
                warmup_ns.push_back(measure_ex_op(false, false));
            }
            meta_out.warmup_wall_sec = elapsed_sec(warmup_t0, Clock::now());
            const auto [w1, w2] = compute_warmup_halves(warmup_ns);
            meta_out.warmup_first_half_median_ns = w1;
            meta_out.warmup_second_half_median_ns = w2;
        }

        const auto primary_t0 = Clock::now();
        for (std::size_t i = 0; i < target_samples; ++i) {
            const std::int64_t ns = measure_ex_op(true, i + 1U == target_samples);
            samples_out.push_back(ns);
            total_elapsed_ns += static_cast<std::uint64_t>(std::max<std::int64_t>(0, ns));
        }
        meta_out.primary_wall_sec = elapsed_sec(primary_t0, Clock::now());

        if (saw_incoming) {
            meta_out.id_history.first_incoming_id = first_incoming_seen;
            meta_out.id_history.last_incoming_id = last_incoming_seen;
        }

        if (!exchange.has_value() || !sink.has_value()) {
            fail_stop();
        }
        Exchange& active_exchange = *exchange;
        RecordingEventSink& active_sink = *sink;

        const auto local_snap = active_exchange.snapshot(kLocalInstrument);
        if (!local_snap.has_value()) {
            counts_ok = false;
        } else {
            const std::size_t expected_orders =
                is_grow ? (spec.meta.total_orders - spec.sweep_f) : spec.meta.total_orders;
            if ((local_snap->bids.size() + local_snap->asks.size()) != expected_orders) {
                counts_ok = false;
            }
        }
        if (spec.kind == CellKind::q4_routing) {
            const auto remote_snap = active_exchange.snapshot(kRemoteInstrument);
            if (!remote_snap.has_value() ||
                (remote_snap->bids.size() + remote_snap->asks.size()) != spec.meta.remote_orders) {
                counts_ok = false;
            }
        }

        meta_out.estimated_peak_batch_bytes = estimate_exchange_bytes(
            spec.meta.price_levels, spec.meta.total_orders, spec.meta.remote_orders);

        std::size_t zt = 0;
        for (const std::int64_t v : samples_out) {
            if (v == 0) {
                zt += 1U;
            }
        }
        if (cfg.companion_batches && !check_resolution_gate(samples_out, zt, clock_resolution_ns)) {
            if (is_routing_partial) {
                const auto companion_t0 = Clock::now();
                constexpr std::size_t kCompB = 64U;
                meta_out.companion_batch_size = kCompB;
                companion_samples_out.reserve(cfg.batch_samples);
                for (std::size_t b = 0; b < cfg.batch_samples; ++b) {
                    const auto t0 = Clock::now();
                    for (std::size_t i = 0; i < kCompB; ++i) {
                        auto res = active_exchange.newOrder(cmd.participant_id, req);
                        do_not_optimize(res);
                        compiler_barrier();
                    }
                    const auto t1 = Clock::now();
                    companion_samples_out.push_back(static_cast<std::int64_t>(
                        std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count()));
                    if (active_sink.publicEvents().size() !=
                        kCompB * ref.expected_counts.public_events) {
                        counts_ok = false;
                    }
                    active_sink.clear();
                }
                meta_out.companion_wall_sec = elapsed_sec(companion_t0, Clock::now());
            } else if (spec.kind != CellKind::q4_routing) {
                const auto companion_t0 = Clock::now();
                constexpr std::size_t kCompB = 16U;
                meta_out.companion_batch_size = kCompB;
                companion_samples_out.reserve(cfg.batch_samples);
                for (std::size_t b = 0; b < cfg.batch_samples; ++b) {
                    std::vector<RecordingEventSink> sinks(kCompB);
                    std::vector<std::optional<EventPublisher>> pubs(kCompB);
                    std::vector<std::optional<Exchange>> exs(kCompB);
                    std::vector<Exchange*> ex_ptrs(kCompB, nullptr);
                    for (std::size_t i = 0; i < kCompB; ++i) {
                        auto& pub = pubs[i].emplace(sinks[i]);
                        auto& ex = exs[i].emplace(pub);
                        register_local_checked(ex);
                        if (!is_grow) {
                            prime_exchange(ex, sinks[i]);
                        }
                        seed_exchange(ex, sinks[i], fx.local_seed);
                        ex_ptrs[i] = &ex;
                    }
                    const auto t0 = Clock::now();
                    for (std::size_t i = 0; i < kCompB; ++i) {
                        auto res = ex_ptrs[i]->newOrder(cmd.participant_id, req);
                        do_not_optimize(res);
                        compiler_barrier();
                    }
                    const auto t1 = Clock::now();
                    companion_samples_out.push_back(static_cast<std::int64_t>(
                        std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count()));
                    for (std::size_t i = 0; i < kCompB; ++i) {
                        if (sinks[i].publicEvents().size() != ref.expected_counts.public_events) {
                            counts_ok = false;
                        }
                    }
                }
                meta_out.companion_wall_sec = elapsed_sec(companion_t0, Clock::now());
                meta_out.estimated_peak_batch_bytes =
                    static_cast<std::uint64_t>(kCompB) *
                    estimate_exchange_bytes(spec.meta.price_levels, spec.meta.total_orders, 0U);
            }
        }
    }

    const bool digest_ok = obs_digest == expected_digest;
    const bool verify_ok = counts_ok && digest_ok;
    batches_out.push_back(BatchRecord{
        .cell_id = spec.meta.cell_id,
        .mode = "single_op",
        .batch_idx = 0U,
        .ops = target_samples,
        .total_elapsed_ns = static_cast<std::int64_t>(total_elapsed_ns),
        .digest_ok = digest_ok,
        .counts_ok = counts_ok,
        .expected_work_digest = expected_digest,
        .observed_work_digest = obs_digest,
    });
    meta_out.batch_verifications_total = 1U;
    meta_out.batch_verifications_passed = verify_ok ? 1U : 0U;
}

[[nodiscard]] inline int run_validate(const RunnerConfig& cfg)
{
    std::filesystem::create_directories(cfg.out_dir);
    const auto catalog = filter_catalog(build_catalog(), cfg.cell_filter);

    std::size_t passed = 0;
    std::vector<ValidationRecord> records;
    records.reserve(catalog.size());
    for (const CellSpec& spec : catalog) {
        ValidationRecord rec = validate_cell(spec, cfg.seed);
        if (rec.passed) {
            passed += 1U;
        } else {
            std::cerr << "[FAIL] validate " << rec.cell_id << ": " << rec.error << '\n';
        }
        records.push_back(std::move(rec));
    }

    const bool all_passed = passed == catalog.size();
    const std::string out_path = cfg.out_dir + "/validation.json";
    std::ofstream out(out_path);
    if (!out) {
        std::cerr << "Failed to open " << out_path << '\n';
        return 1;
    }

    out << "{\n"
        << "  \"schema_version\": " << json_string(kSchemaVersion) << ",\n"
        << "  \"generator_version\": " << json_string(kGeneratorVersion) << ",\n"
        << "  \"seed\": " << cfg.seed << ",\n"
        << "  \"passed\": " << (all_passed ? "true" : "false") << ",\n"
        << "  \"oracle_checks_passed\": " << passed << ",\n"
        << "  \"oracle_checks_total\": " << catalog.size() << ",\n"
        << "  \"cells\": [\n";
    for (std::size_t i = 0; i < records.size(); ++i) {
        const ValidationRecord& r = records[i];
        out << "    {\"cell_id\":" << json_string(r.cell_id)
            << ",\"fixture_digest\":" << json_string(hex_u64(r.fixture_digest))
            << ",\"work_digest\":" << json_string(hex_u64(r.work_digest))
            << ",\"expected_work_digest\":" << json_string(hex_u64(r.expected_work_digest))
            << ",\"structural_work_digest\":" << json_string(hex_u64(r.structural_work_digest))
            << ",\"expected_structural_work_digest\":"
            << json_string(hex_u64(r.expected_structural_work_digest))
            << ",\"snapshot_digest\":" << json_string(hex_u64(r.snapshot_digest))
            << ",\"expected_snapshot_digest\":" << json_string(hex_u64(r.expected_snapshot_digest))
            << ",\"expected_counts\":" << work_counts_to_json(r.expected_counts)
            << ",\"observed_counts\":" << work_counts_to_json(r.observed_counts)
            << ",\"id_history\":" << id_history_to_json(r.id_history)
            << ",\"passed\":" << (r.passed ? "true" : "false")
            << ",\"error\":" << json_string(r.error) << "}" << (i + 1U < records.size() ? "," : "")
            << "\n";
    }
    out << "  ]\n}\n";
    std::cout << "Validation: " << passed << "/" << catalog.size() << " passed -> " << out_path
              << '\n';
    return all_passed ? 0 : 1;
}

[[nodiscard]] inline int run_timed(const RunnerConfig& cfg)
{
    using Clock = std::chrono::steady_clock;
    std::filesystem::create_directories(cfg.out_dir);

    const std::string started_utc = utc_now_iso8601();
    const auto run_t0 = Clock::now();
    const std::string loadavg_before = read_loadavg_json();
    const ClockCalibration cal = calibrate_clock(10'000U);
    const CanaryResult canary_start = run_canary(cfg.seed);

    const auto catalog = filter_catalog(build_catalog(), cfg.cell_filter);
    const std::uint64_t order_seed = cfg.seed + static_cast<std::uint64_t>(cfg.run_index);
    const auto order = build_randomized_order(catalog, order_seed);

    const std::string csv_path = cfg.out_dir + "/" + cfg.run_id + ".samples.csv";
    const std::string batches_path = cfg.out_dir + "/" + cfg.run_id + ".batches.json";
    const std::string meta_path = cfg.out_dir + "/" + cfg.run_id + ".meta.json";

    std::ofstream csv(csv_path);
    if (!csv) {
        std::cerr << "Failed to open " << csv_path << '\n';
        return 1;
    }
    csv << "run_id,cell_id,mode,batch_size,sample_idx,elapsed_ns\n";

    std::vector<BatchRecord> all_batches;
    std::vector<CellRunMeta> cell_metas;
    cell_metas.reserve(catalog.size());
    bool run_ok = true;

    for (std::size_t order_idx = 0; order_idx < order.size(); ++order_idx) {
        const CellSpec& spec = catalog[order[order_idx]];
        const ValidationRecord ref = validate_cell(spec, cfg.seed);
        if (!ref.passed) {
            std::cerr << "[FAIL] pre-timed oracle check failed for " << spec.meta.cell_id << ": "
                      << ref.error << '\n';
            run_ok = false;
            break;
        }

        const CellFixture fx = build_fixture(spec, cfg.seed);
        CellRunMeta cm;
        cm.meta = spec.meta;
        cm.measurement_mode = std::string(measurement_mode_name(spec.meta.planned_mode));
        cm.execution_order_index = order_idx;
        cm.fixture_digest = ref.fixture_digest;
        cm.expected_counts = ref.expected_counts;
        cm.id_history = ref.id_history;

        std::vector<std::int64_t> samples;
        std::vector<std::int64_t> companion_samples;
        const std::size_t before_batches = all_batches.size();
        const auto cell_t0 = Clock::now();

        switch (spec.kind) {
        case CellKind::q6_ladder_read:
            cm.batch_size = 1024U;
            run_batched_read(spec, fx, ref, cfg, cm.batch_size, samples, all_batches, cm);
            break;
        case CellKind::q1_insert:
            if (spec.meta.boundary == BoundaryKind::ladder) {
                cm.batch_size = 128U;
                run_batched_ladder_insert(spec, fx, ref, cfg, cm.batch_size, samples, all_batches,
                                          cm);
            } else {
                cm.batch_size = 1U;
                run_single_op_and_optional_companion(spec, fx, ref, cfg, cal.clock_resolution_ns,
                                                     samples, companion_samples, all_batches, cm);
            }
            break;
        case CellKind::q1_match_state:
            if (spec.meta.boundary == BoundaryKind::ladder) {
                cm.batch_size = 128U;
                run_batched_ladder_match(spec, fx, ref, cfg, cm.batch_size, samples, all_batches,
                                         cm);
            } else {
                cm.batch_size = 1U;
                run_single_op_and_optional_companion(spec, fx, ref, cfg, cal.clock_resolution_ns,
                                                     samples, companion_samples, all_batches, cm);
            }
            break;
        case CellKind::q5_recorder_clear:
            cm.batch_size = 256U;
            run_batched_recorder_clear(spec, fx, ref, cfg, cm.batch_size, samples, all_batches, cm);
            break;
        case CellKind::ctrl_rejection:
            cm.batch_size = 256U;
            run_batched_rejection(spec, fx, ref, cfg, cm.batch_size, samples, all_batches, cm);
            break;
        case CellKind::sustained_cycle:
            run_sustained(spec, fx, ref, cfg, samples, all_batches, cm);
            break;
        case CellKind::q2_sweep:
        case CellKind::q3_prior_h:
        case CellKind::q3_grow_warm:
        case CellKind::q4_routing:
        case CellKind::q5_snapshot:
            cm.batch_size = 1U;
            run_single_op_and_optional_companion(spec, fx, ref, cfg, cal.clock_resolution_ns,
                                                 samples, companion_samples, all_batches, cm);
            break;
        }

        const auto cell_t1 = Clock::now();
        cm.cell_wall_sec = elapsed_sec(cell_t0, cell_t1);
        cm.sample_count = samples.size();
        cm.companion_sample_count = companion_samples.size();
        std::size_t zero_ticks = 0;
        for (const std::int64_t v : samples) {
            if (v == 0) {
                zero_ticks += 1U;
            }
        }
        cm.zero_tick_count = zero_ticks;
        cm.zero_tick_fraction =
            samples.empty() ? 0.0
                            : static_cast<double>(zero_ticks) / static_cast<double>(samples.size());

        write_sample_rows(csv, cfg.run_id, spec.meta.cell_id, cm.measurement_mode, cm.batch_size,
                          samples);
        if (!companion_samples.empty() && cm.companion_batch_size.has_value()) {
            write_sample_rows(csv, cfg.run_id, spec.meta.cell_id, "batched_mean",
                              *cm.companion_batch_size, companion_samples);
        }

        for (std::size_t bi = before_batches; bi < all_batches.size(); ++bi) {
            if (!all_batches[bi].digest_ok || !all_batches[bi].counts_ok) {
                std::cerr << "[FAIL] batch verification failed for " << spec.meta.cell_id
                          << " batch=" << all_batches[bi].batch_idx << '\n';
                run_ok = false;
                break;
            }
        }
        cell_metas.push_back(std::move(cm));
        if (!run_ok) {
            break;
        }
    }

    const CanaryResult canary_end = run_canary(cfg.seed);
    const double canary_drift_pct =
        canary_start.p50_ns > 0 ? (static_cast<double>(canary_end.p50_ns - canary_start.p50_ns) /
                                   static_cast<double>(canary_start.p50_ns)) *
                                      100.0
                                : 0.0;
    const std::string loadavg_after = read_loadavg_json();
    const auto run_t1 = Clock::now();
    const double duration_sec =
        static_cast<double>(
            std::chrono::duration_cast<std::chrono::milliseconds>(run_t1 - run_t0).count()) /
        1000.0;
    const std::string finished_utc = utc_now_iso8601();

    {
        std::ofstream bout(batches_path);
        bout << "{\n"
             << "  \"schema_version\": " << json_string(kSchemaVersion) << ",\n"
             << "  \"run_id\": " << json_string(cfg.run_id) << ",\n"
             << "  \"batches\": [\n";
        for (std::size_t i = 0; i < all_batches.size(); ++i) {
            const BatchRecord& b = all_batches[i];
            bout << "    {\"cell_id\":" << json_string(b.cell_id)
                 << ",\"mode\":" << json_string(b.mode) << ",\"batch_idx\":" << b.batch_idx
                 << ",\"ops\":" << b.ops << ",\"total_elapsed_ns\":" << b.total_elapsed_ns
                 << ",\"digest_ok\":" << (b.digest_ok ? "true" : "false")
                 << ",\"counts_ok\":" << (b.counts_ok ? "true" : "false")
                 << ",\"expected_work_digest\":" << json_string(hex_u64(b.expected_work_digest))
                 << ",\"observed_work_digest\":" << json_string(hex_u64(b.observed_work_digest))
                 << "}" << (i + 1U < all_batches.size() ? "," : "") << "\n";
        }
        bout << "  ]\n}\n";
    }

    const char* env_power = std::getenv("GOJUPA_POWER_INFO");
    const char* env_thermal = std::getenv("GOJUPA_THERMAL_INFO");
    const std::string power_info = (env_power != nullptr && env_power[0] != '\0')
                                       ? std::string(env_power)
                                       : std::string("unknown");
    const std::string thermal_info = (env_thermal != nullptr && env_thermal[0] != '\0')
                                         ? std::string(env_thermal)
                                         : std::string("unknown");

    {
        std::ofstream mout(meta_path);
        mout << "{\n"
             << "  \"schema_version\": " << json_string(kSchemaVersion) << ",\n"
             << "  \"generator_version\": " << json_string(kGeneratorVersion) << ",\n"
             << "  \"seed\": " << cfg.seed << ",\n"
             << "  \"run_id\": " << json_string(cfg.run_id) << ",\n"
             << "  \"run_index\": " << cfg.run_index << ",\n"
             << "  \"order_seed\": " << order_seed << ",\n"
             << "  \"started_utc\": " << json_string(started_utc) << ",\n"
             << "  \"finished_utc\": " << json_string(finished_utc) << ",\n"
             << "  \"duration_sec\": " << std::fixed << std::setprecision(3) << duration_sec
             << ",\n"
             << "  \"status\": " << json_string(run_ok ? "ok" : "failed") << ",\n"
             << "  \"clock_resolution_ns\": " << cal.clock_resolution_ns << ",\n"
             << "  \"empty_overhead_ns\": {\"p50_ns\":" << cal.empty_overhead_p50_ns
             << ",\"p95_ns\":" << cal.empty_overhead_p95_ns
             << ",\"min_ns\":" << cal.empty_overhead_min_ns
             << ",\"max_ns\":" << cal.empty_overhead_max_ns << "},\n"
             << "  \"canary_start\": " << format_canary_json(canary_start) << ",\n"
             << "  \"canary_end\": " << format_canary_json(canary_end) << ",\n"
             << "  \"canary_drift_pct\": " << std::fixed << std::setprecision(3) << canary_drift_pct
             << ",\n"
             << "  \"loadavg_before\": " << loadavg_before << ",\n"
             << "  \"loadavg_after\": " << loadavg_after << ",\n"
             << "  \"power_info\": " << json_string(power_info) << ",\n"
             << "  \"thermal_info\": " << json_string(thermal_info) << ",\n"
             << "  \"config\": {\"samples\":" << cfg.samples << ",\"sweep_samples\":"
             << (cfg.sweep_samples.has_value() ? std::to_string(*cfg.sweep_samples) : "null")
             << ",\"batch_samples\":" << cfg.batch_samples << ",\"warmup\":" << cfg.warmup
             << ",\"sustained_seconds\":" << std::fixed << std::setprecision(3)
             << cfg.sustained_seconds << ",\"sustained_batches\":" << cfg.sustained_batches
             << ",\"companion_batches\":" << (cfg.companion_batches ? "true" : "false") << "},\n"
             << "  \"cells\": [\n";
        for (std::size_t i = 0; i < cell_metas.size(); ++i) {
            const CellRunMeta& c = cell_metas[i];
            mout << "    {\"cell_id\":" << json_string(c.meta.cell_id)
                 << ",\"group\":" << json_string(c.meta.group)
                 << ",\"boundary\":" << json_string(boundary_name(c.meta.boundary))
                 << ",\"variant\":" << json_string(c.meta.variant)
                 << ",\"side\":" << json_string(c.meta.side)
                 << ",\"params\":" << json_string(c.meta.params)
                 << ",\"measurement_mode\":" << json_string(c.measurement_mode)
                 << ",\"batch_size\":" << c.batch_size << ",\"sample_count\":" << c.sample_count
                 << ",\"cell_wall_sec\":" << std::fixed << std::setprecision(4) << c.cell_wall_sec
                 << ",\"warmup_wall_sec\":" << std::fixed << std::setprecision(4)
                 << c.warmup_wall_sec << ",\"primary_wall_sec\":" << std::fixed
                 << std::setprecision(4) << c.primary_wall_sec
                 << ",\"companion_wall_sec\":" << std::fixed << std::setprecision(4)
                 << c.companion_wall_sec << ",\"zero_tick_count\":" << c.zero_tick_count
                 << ",\"zero_tick_fraction\":" << std::fixed << std::setprecision(6)
                 << c.zero_tick_fraction << ",\"warmup_first_half_median_ns\":"
                 << json_opt_i64(c.warmup_first_half_median_ns)
                 << ",\"warmup_second_half_median_ns\":"
                 << json_opt_i64(c.warmup_second_half_median_ns)
                 << ",\"batch_verifications_passed\":" << c.batch_verifications_passed
                 << ",\"batch_verifications_total\":" << c.batch_verifications_total
                 << ",\"estimated_peak_batch_bytes\":" << c.estimated_peak_batch_bytes
                 << ",\"payload_bytes\":" << c.meta.payload_bytes
                 << ",\"observable_capacity_before\":" << json_opt_u64(c.observable_capacity_before)
                 << ",\"observable_capacity_after\":" << json_opt_u64(c.observable_capacity_after)
                 << ",\"private_capacity_status\":" << json_string(c.meta.private_capacity_status)
                 << ",\"id_history\":" << id_history_to_json(c.id_history)
                 << ",\"execution_order_index\":" << c.execution_order_index
                 << ",\"companion_batch_size\":"
                 << (c.companion_batch_size.has_value() ? std::to_string(*c.companion_batch_size)
                                                        : "null")
                 << ",\"companion_sample_count\":" << c.companion_sample_count
                 << ",\"fixture_digest\":" << json_string(hex_u64(c.fixture_digest))
                 << ",\"expected_counts\":" << work_counts_to_json(c.expected_counts)
                 << ",\"notes\":[";
            for (std::size_t ni = 0; ni < c.meta.notes.size(); ++ni) {
                if (ni > 0U) {
                    mout << ",";
                }
                mout << json_string(c.meta.notes[ni]);
            }
            mout << "],\"sustained_metrics\":";
            if (!c.sustained_metrics.has_value()) {
                mout << "null";
            } else {
                const SustainedMetrics& sm = *c.sustained_metrics;
                mout << "{\"cycles\":" << sm.cycles << ",\"submissions\":" << sm.submissions
                     << ",\"executions\":" << sm.executions << ",\"fills\":" << sm.fills
                     << ",\"trades\":" << sm.trades << ",\"depth_updates\":" << sm.depth_updates
                     << ",\"private_events\":" << sm.private_events
                     << ",\"public_events\":" << sm.public_events
                     << ",\"submissions_per_sec\":" << std::fixed << std::setprecision(2)
                     << sm.submissions_per_sec << ",\"executions_per_sec\":" << std::fixed
                     << std::setprecision(2) << sm.executions_per_sec
                     << ",\"ns_per_cycle\":" << std::fixed << std::setprecision(2)
                     << sm.ns_per_cycle << ",\"batches\":[";
                for (std::size_t bi = 0; bi < sm.batches.size(); ++bi) {
                    const auto& bm = sm.batches[bi];
                    if (bi > 0U) {
                        mout << ",";
                    }
                    mout << "{\"batch_idx\":" << bm.batch_idx << ",\"cycles\":" << bm.cycles
                         << ",\"submissions\":" << bm.submissions
                         << ",\"executions\":" << bm.executions << ",\"fills\":" << bm.fills
                         << ",\"trades\":" << bm.trades << ",\"depth_updates\":" << bm.depth_updates
                         << ",\"batch_elapsed_ns\":" << bm.batch_elapsed_ns
                         << ",\"submissions_per_sec\":" << std::fixed << std::setprecision(2)
                         << bm.submissions_per_sec << ",\"executions_per_sec\":" << std::fixed
                         << std::setprecision(2) << bm.executions_per_sec
                         << ",\"ns_per_cycle\":" << std::fixed << std::setprecision(2)
                         << bm.ns_per_cycle << "}";
                }
                mout << "]}";
            }
            mout << "}" << (i + 1U < cell_metas.size() ? "," : "") << "\n";
        }
        mout << "  ]\n}\n";
    }

    std::cout << "Timed run " << cfg.run_id << ": " << (run_ok ? "ok" : "failed") << " ("
              << cell_metas.size() << " cells, " << std::fixed << std::setprecision(2)
              << duration_sec << "s, clock_res=" << cal.clock_resolution_ns
              << "ns, canary_drift=" << canary_drift_pct << "%)\n";
    return run_ok ? 0 : 1;
}

}  // namespace gojupa::b1
