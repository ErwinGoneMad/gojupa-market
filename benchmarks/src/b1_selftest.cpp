#include "b1_oracle.hpp"
#include "b1_types.hpp"
#include "b1_workloads.hpp"

#include <chrono>
#include <iostream>
#include <set>
#include <string>
#include <vector>

namespace {

using namespace gojupa;
using namespace gojupa::b1;

bool check(bool condition, const char* message)
{
    if (!condition) {
        std::cerr << "[FAIL] " << message << '\n';
        return false;
    }
    return true;
}

bool test_catalog_integrity()
{
    const auto catalog = build_catalog();
    if (!check(catalog.size() == 278U, "catalog size must be 278")) {
        return false;
    }
    std::set<std::string> seen;
    std::size_t d080_read_count = 0;
    std::size_t d080_match_count = 0;
    for (const CellSpec& spec : catalog) {
        if (!check(seen.insert(spec.meta.cell_id).second, "duplicate cell_id in catalog")) {
            std::cerr << "  duplicate: " << spec.meta.cell_id << '\n';
            return false;
        }
        if (spec.meta.d080 == D080Kind::no_alloc_no_free) {
            d080_read_count += 1U;
        } else if (spec.meta.d080 == D080Kind::no_alloc_free_allowed) {
            d080_match_count += 1U;
        }
        const CellFixture fx1 = build_fixture(spec, kDefaultSeed);
        const CellFixture fx2 = build_fixture(spec, kDefaultSeed);
        if (!check(fx1.fixture_digest == fx2.fixture_digest, "fixture digest not deterministic")) {
            return false;
        }
    }
    if (!check(d080_read_count == 19U, "expected 19 D080 read cells")) {
        return false;
    }
    if (!check(d080_match_count == 24U, "expected 24 D080 ladder match cells")) {
        return false;
    }
    return true;
}

bool test_hand_computed_f4_l2()
{
    // Hand-computed F=4, L=2 exact & residual (buy):
    // 2 unit sells at 1000 (IDs 0, 1), 2 unit sells at 1001 (IDs 2, 3), 1020 across 1002..1127.
    for (const bool is_residual : {false, true}) {
        const std::string target = is_residual ? "q2_sweep_grid__exchange__residual__buy__F=4_L=2"
                                               : "q2_sweep_grid__exchange__exact__buy__F=4_L=2";
        RecordingEventSink sink;
        EventPublisher publisher{sink};
        Exchange exchange{publisher};
        register_local_checked(exchange);
        // Intentionally unprimed so OrderIds start at 0 exactly matching the hand fixture.
        const auto seed = build_sweep_seed(Side::buy, 128U, 1024U, 4U, 2U);
        seed_exchange(exchange, sink, seed);

        const Quantity qty{is_residual ? 5U : 4U};
        const auto res =
            exchange.newOrder(taker_participant(0U), NewOrderRequest{
                                                         .instrument_id = kLocalInstrument,
                                                         .side = Side::buy,
                                                         .price = Price::fromWhole(1001),
                                                         .quantity = qty,
                                                     });
        if (!check(res.has_value() && res->value() == 1024ULL,
                   "hand fixture F=4,L=2 order id == 1024")) {
            return false;
        }
        const SinkEventSummary s = summarize_sink(sink);
        const std::uint64_t expected_depth_updates = is_residual ? 3ULL : 2ULL;
        const std::uint64_t expected_public = is_residual ? 7ULL : 6ULL;
        if (!check(s.fills == 8ULL && s.trades == 4ULL &&
                       s.depth_updates == expected_depth_updates && s.private_events == 8ULL &&
                       s.public_events == expected_public,
                   target.c_str())) {
            return false;
        }
        const auto snap = exchange.snapshot(kLocalInstrument);
        if (!snap.has_value()) {
            return check(false, "hand fixture snapshot exists");
        }
        const OracleSnapshot ora_snap = to_oracle_snapshot(*snap);
        if (!check(depth_from_snapshot(ora_snap, Side::sell, Price::fromWhole(1000)) == 0ULL &&
                       depth_from_snapshot(ora_snap, Side::sell, Price::fromWhole(1001)) == 0ULL &&
                       depth_from_snapshot(ora_snap, Side::buy, Price::fromWhole(1001)) ==
                           (is_residual ? 1ULL : 0ULL),
                   "hand fixture depths match")) {
            return false;
        }
    }
    return true;
}

bool test_hand_computed_sustained_and_rejection()
{
    // Sustained cycle: 66/64/128/64/72, empty book after each half.
    RecordingEventSink sink;
    EventPublisher publisher{sink};
    Exchange exchange{publisher};
    register_local_checked(exchange);
    const auto cmds = build_sustained_cycle_commands();
    std::uint64_t digest = 0;
    const WorkCounts counts = execute_sustained_cycle(exchange, sink, cmds, digest);
    if (!check(counts.submissions == 66ULL && counts.executions == 64ULL &&
                   counts.fills == 128ULL && counts.trades == 64ULL &&
                   counts.depth_updates == 72ULL && counts.private_events == 128ULL &&
                   counts.public_events == 136ULL,
               "sustained cycle hand counts 66/64/128/64/72")) {
        return false;
    }
    const auto snap = exchange.snapshot(kLocalInstrument);
    if (!check(snap.has_value() && snap->bids.empty() && snap->asks.empty(),
               "sustained cycle leaves book empty")) {
        return false;
    }

    // reject_zero_on_unknown precedence & zero ID consumed.
    OracleExchange oracle;
    (void)oracle.registerInstrument(kLocalInstrument);
    const auto rej =
        exchange.newOrder(taker_participant(0U), NewOrderRequest{
                                                     .instrument_id = kUnknownInstrument,
                                                     .side = Side::buy,
                                                     .price = Price::fromWhole(1000),
                                                     .quantity = Quantity{0U},
                                                 });
    if (!check(!rej.has_value() && rej.error() == RejectReason::zero_quantity,
               "reject_zero_on_unknown returns zero_quantity")) {
        return false;
    }
    const SinkEventSummary s = summarize_sink(sink);
    if (!check(s.rejections == 1ULL && s.private_events == 1ULL && s.public_events == 0ULL,
               "reject_zero_on_unknown event counts")) {
        return false;
    }
    const auto next_ok =
        exchange.newOrder(maker_participant(0U), NewOrderRequest{
                                                     .instrument_id = kLocalInstrument,
                                                     .side = Side::sell,
                                                     .price = Price::fromWhole(1000),
                                                     .quantity = Quantity{1U},
                                                 });
    if (!check(next_ok.has_value() && next_ok->value() == 66ULL,
               "reject_zero_on_unknown consumes zero OrderIds")) {
        return false;
    }
    return true;
}

bool test_negative_controls()
{
    OracleSnapshot good{
        .bids = {Order{.id = OrderId{1ULL},
                       .price = Price::fromWhole(999),
                       .quantity = must_positive(5U),
                       .side = Side::buy}},
        .asks = {},
    };
    OracleSnapshot bad_qty = good;
    bad_qty.bids[0].quantity = must_positive(4U);
    if (!check(compare_snapshots(good, bad_qty).has_value(),
               "corrupted snapshot qty must fail comparison")) {
        return false;
    }

    WorkCounts c_ok{.executions = 4ULL, .fills = 8ULL, .trades = 4ULL, .depth_updates = 2ULL};
    WorkCounts c_bad = c_ok;
    c_bad.depth_updates = 3ULL;
    if (!check(compare_work_counts(c_ok, c_bad).has_value(),
               "corrupted work count must fail comparison")) {
        return false;
    }

    const std::uint64_t d1 = digest_work(true, 1024ULL, 0U, {}, c_ok, {{1000, 0}});
    const std::uint64_t d2 = digest_work(true, 1024ULL, 1U, {}, c_ok, {{1000, 0}});
    if (!check(compare_digests("work_digest", d1, d2).has_value(),
               "corrupted work digest must fail comparison")) {
        return false;
    }

    const std::uint64_t s1 = digest_structural_work(true, 0ULL, 0U, {}, c_ok, {{1000, 0}});
    const std::uint64_t s2 = digest_structural_work(true, 0ULL, 0U, {}, c_bad, {{1000, 0}});
    const std::uint64_t s3 = digest_structural_work(true, 0ULL, 0U, {}, c_ok, {{1000, 1}});
    if (!check(compare_digests("structural_work_digest_counts", s1, s2).has_value() &&
                   compare_digests("structural_work_digest_depth", s1, s3).has_value(),
               "corrupted structural work digest must fail comparison")) {
        return false;
    }

    const std::uint64_t sus1 = digest_structural_sustained(c_ok, true);
    const std::uint64_t sus2 = digest_structural_sustained(c_ok, false);
    if (!check(compare_digests("structural_sustained_empty", sus1, sus2).has_value(),
               "non-empty sustained book must fail structural digest")) {
        return false;
    }
    return true;
}

bool test_in_place_reset_equivalence()
{
    // Verify insert_existing_level in-place FIFO turnover keeps P=64 and N=512 intact.
    const auto catalog = build_catalog();
    const CellSpec* ins_spec = nullptr;
    for (const CellSpec& s : catalog) {
        if (s.meta.cell_id == "q1_insert__book__insert_existing_level__buy__P=64_N=512") {
            ins_spec = &s;
            break;
        }
    }
    if (!check(ins_spec != nullptr, "find q1_insert existing cell")) {
        return false;
    }
    const CellFixture fx = build_fixture(*ins_spec, kDefaultSeed);
    OrderBook book;
    MatchResult scratch{
        .incoming_order_id = OrderId{0U},
        .incoming_remaining_quantity = Quantity{0U},
        .executions = {},
    };
    seed_book(book, fx.local_seed, scratch);
    std::uint64_t next_id = fx.local_seed.size();
    const MeasuredCommandSpec& cmd = fx.commands[0];
    for (int i = 0; i < 16; ++i) {
        book.newOrder(
            Order{
                .id = OrderId{next_id++},
                .price = cmd.price,
                .quantity = must_positive(1U),
                .side = cmd.side,
            },
            scratch);
        if (!check(book.depthAt(cmd.side, cmd.price).value() == 9ULL,
                   "depth at best level after insert_existing == 9")) {
            return false;
        }
        book.newOrder(
            Order{
                .id = OrderId{next_id++},
                .price = cmd.price,
                .quantity = must_positive(1U),
                .side = opposite_side(cmd.side),
            },
            scratch);
        if (!check(book.depthAt(cmd.side, cmd.price).value() == 8ULL,
                   "depth at best level after in-place reset == 8")) {
            return false;
        }
    }
    const BookSnapshot snap = book.snapshot();
    if (!check(snap.bids.size() == 512U && snap.asks.empty(),
               "insert_existing in-place reset keeps N=512")) {
        return false;
    }
    return true;
}

bool test_dce_survival_and_batch_scaling()
{
    using Clock = std::chrono::steady_clock;

    auto make_ladder = [](std::uint32_t p) {
        PriceLadder ladder;
        const std::uint32_t per_level = 512U / p;
        std::uint64_t id = 0;
        for (std::uint32_t i = 0; i < p; ++i) {
            const Price price = Price::fromWhole(kBasePriceTick + static_cast<std::int64_t>(i));
            for (std::uint32_t j = 0; j < per_level; ++j) {
                ladder.addRestingOrder(Order{
                    .id = OrderId{id++},
                    .price = price,
                    .quantity = must_positive(1U),
                    .side = Side::sell,
                });
            }
        }
        return ladder;
    };

    auto time_lowest = [](const PriceLadder& ladder, std::size_t ops) -> std::int64_t {
        const auto t0 = Clock::now();
        for (std::size_t i = 0; i < ops; ++i) {
            auto p = ladder.lowestPrice();
            do_not_optimize(p);
            compiler_barrier();
        }
        const auto t1 = Clock::now();
        return static_cast<std::int64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count());
    };

    auto time_depth = [](const PriceLadder& ladder, Price target, std::size_t ops) -> std::int64_t {
        const auto t0 = Clock::now();
        for (std::size_t i = 0; i < ops; ++i) {
            Price q = target;
            do_not_optimize(q);
            auto d = ladder.depthAt(q);
            do_not_optimize(d);
            compiler_barrier();
        }
        const auto t1 = Clock::now();
        return static_cast<std::int64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count());
    };

    const PriceLadder l1 = make_ladder(1U);
    const PriceLadder l256 = make_ladder(256U);
    constexpr std::size_t kBaseOps = 200'000U;

    // Take minimum of 3 trials to reduce transient OS noise.
    auto best_of_3 = [](auto&& fn) {
        std::int64_t best = fn();
        for (int i = 0; i < 2; ++i) {
            const std::int64_t v = fn();
            if (v < best) {
                best = v;
            }
        }
        return best;
    };

    const std::int64_t low_b = best_of_3([&]() { return time_lowest(l256, kBaseOps); });
    const std::int64_t low_2b = best_of_3([&]() { return time_lowest(l256, kBaseOps * 2U); });
    const std::int64_t d1_b =
        best_of_3([&]() { return time_depth(l1, Price::fromWhole(1000), kBaseOps); });
    const std::int64_t d256_b =
        best_of_3([&]() { return time_depth(l256, Price::fromWhole(1128), kBaseOps); });
    const std::int64_t d256_2b =
        best_of_3([&]() { return time_depth(l256, Price::fromWhole(1128), kBaseOps * 2U); });

    std::cout << "DCE scaling: lowest(B)=" << low_b << "ns lowest(2B)=" << low_2b
              << "ns depth_P1(B)=" << d1_b << "ns depth_P256(B)=" << d256_b
              << "ns depth_P256(2B)=" << d256_2b << "ns\n";

    if (!check(low_b > 0 && low_2b > low_b * 1.4,
               "lowestPrice did not scale with batch size (possible DCE)")) {
        return false;
    }
    if (!check(d256_b > 0 && d256_2b > d256_b * 1.4,
               "depthAt did not scale with batch size (possible DCE)")) {
        return false;
    }
    if (!check(d256_b > d1_b, "expected depthAt(P=256) > depthAt(P=1)")) {
        return false;
    }
    return true;
}

}  // namespace

int main()
{
    const bool ok = test_catalog_integrity() && test_hand_computed_f4_l2() &&
                    test_hand_computed_sustained_and_rejection() && test_negative_controls() &&
                    test_in_place_reset_equivalence() && test_dce_survival_and_batch_scaling();
    if (!ok) {
        std::cerr << "B1 selftest FAILED\n";
        return 1;
    }
    std::cout << "B1 selftest PASSED\n";
    return 0;
}
