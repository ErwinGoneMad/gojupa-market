#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <limits>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace gojupa::b1 {

inline constexpr std::string_view kSchemaVersion = "gojupa.b1.v1";
inline constexpr std::string_view kGeneratorVersion = "b1_gen_v1";
inline constexpr std::uint64_t kDefaultSeed = 42ULL;
inline constexpr std::int64_t kBasePriceTick = 1000;
inline constexpr std::uint32_t kRoutingPartialFrontQty = 200'000U;
inline constexpr std::uint32_t kPartialFillFrontQty = 200'000U;

inline void compiler_barrier() noexcept
{
    __asm__ __volatile__("" : : : "memory");
}

template <typename T> inline void do_not_optimize(T& value) noexcept
{
    if constexpr (std::is_trivially_copyable_v<T> && sizeof(T) <= sizeof(void*)) {
        __asm__ __volatile__("" : "+r,m"(value) : : "memory");
    } else {
        __asm__ __volatile__("" : "+m"(value) : : "memory");
    }
}

template <typename T> inline void do_not_optimize(const T& value) noexcept
{
    if constexpr (std::is_trivially_copyable_v<T> && sizeof(T) <= sizeof(void*)) {
        __asm__ __volatile__("" : : "r,m"(value) : "memory");
    } else {
        __asm__ __volatile__("" : : "m"(value) : "memory");
    }
}

class Fnv1a64 {
public:
    static constexpr std::uint64_t offset_basis = 14695981039346656037ULL;
    static constexpr std::uint64_t prime = 1099511628211ULL;

    void updateU8(std::uint8_t byte) noexcept
    {
        hash_ ^= static_cast<std::uint64_t>(byte);
        hash_ *= prime;
    }

    void updateBytes(const void* data, std::size_t size) noexcept
    {
        const auto* bytes = static_cast<const std::uint8_t*>(data);
        for (std::size_t i = 0; i < size; ++i) {
            updateU8(bytes[i]);
        }
    }

    void updateString(std::string_view text) noexcept
    {
        updateU64(static_cast<std::uint64_t>(text.size()));
        if (!text.empty()) {
            updateBytes(text.data(), text.size());
        }
    }

    void updateU32(std::uint32_t value) noexcept
    {
        for (int shift = 0; shift < 32; shift += 8) {
            updateU8(static_cast<std::uint8_t>((value >> shift) & 0xffU));
        }
    }

    void updateU64(std::uint64_t value) noexcept
    {
        for (int shift = 0; shift < 64; shift += 8) {
            updateU8(static_cast<std::uint8_t>((value >> shift) & 0xffULL));
        }
    }

    void updateI64(std::int64_t value) noexcept
    {
        updateU64(static_cast<std::uint64_t>(value));
    }

    [[nodiscard]] std::uint64_t value() const noexcept
    {
        return hash_;
    }

private:
    std::uint64_t hash_{offset_basis};
};

[[nodiscard]] inline std::string hex_u64(std::uint64_t value)
{
    std::ostringstream oss;
    oss << "0x" << std::hex << std::setfill('0') << std::setw(16) << value;
    return oss.str();
}

[[nodiscard]] inline std::string json_escape(std::string_view input)
{
    std::string out;
    out.reserve(input.size() + 2);
    for (const char ch : input) {
        switch (ch) {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\b':
            out += "\\b";
            break;
        case '\f':
            out += "\\f";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default: {
            const auto code = static_cast<unsigned char>(ch);
            if (code < 0x20U) {
                std::ostringstream hex;
                hex << "\\u" << std::hex << std::setw(4) << std::setfill('0')
                    << static_cast<unsigned int>(code);
                out += hex.str();
            } else {
                out += ch;
            }
            break;
        }
        }
    }
    return out;
}

[[nodiscard]] inline std::string json_string(std::string_view input)
{
    return "\"" + json_escape(input) + "\"";
}

[[nodiscard]] inline std::string json_opt_u64(std::optional<std::uint64_t> value)
{
    if (!value.has_value()) {
        return "null";
    }
    return std::to_string(*value);
}

[[nodiscard]] inline std::string json_opt_i64(std::optional<std::int64_t> value)
{
    if (!value.has_value()) {
        return "null";
    }
    return std::to_string(*value);
}

[[nodiscard]] inline std::string json_opt_double(std::optional<double> value)
{
    if (!value.has_value() || !std::isfinite(*value)) {
        return "null";
    }
    std::ostringstream oss;
    oss << std::setprecision(6) << std::fixed << *value;
    return oss.str();
}

[[nodiscard]] inline std::int64_t sort_and_nearest_rank(std::vector<std::int64_t> values, double p)
{
    if (values.empty()) {
        return 0;
    }
    std::sort(values.begin(), values.end());
    const auto n = static_cast<double>(values.size());
    const auto raw_rank = static_cast<std::int64_t>(std::ceil(p * n));
    const std::size_t clamped_rank = static_cast<std::size_t>(
        std::clamp<std::int64_t>(raw_rank, 1, static_cast<std::int64_t>(values.size())));
    return values[clamped_rank - 1];
}

struct ClockCalibration {
    std::int64_t clock_resolution_ns{0};
    std::int64_t empty_overhead_p50_ns{0};
    std::int64_t empty_overhead_p95_ns{0};
    std::int64_t empty_overhead_min_ns{0};
    std::int64_t empty_overhead_max_ns{0};
};

[[nodiscard]] inline ClockCalibration calibrate_clock(std::size_t iterations = 10'000U)
{
    using Clock = std::chrono::steady_clock;

    std::int64_t min_nonzero = std::numeric_limits<std::int64_t>::max();
    std::size_t transitions = 0;
    auto prev = Clock::now();
    std::size_t guard = 0;
    const std::size_t max_polls = iterations * 500U;
    while (transitions < iterations && guard < max_polls) {
        const auto cur = Clock::now();
        const auto delta = std::chrono::duration_cast<std::chrono::nanoseconds>(cur - prev).count();
        if (delta > 0) {
            min_nonzero = std::min(min_nonzero, static_cast<std::int64_t>(delta));
            ++transitions;
            prev = cur;
        }
        ++guard;
    }
    if (min_nonzero == std::numeric_limits<std::int64_t>::max()) {
        min_nonzero = 1;
    }

    std::vector<std::int64_t> overheads;
    overheads.reserve(iterations);
    for (std::size_t i = 0; i < iterations; ++i) {
        const auto t0 = Clock::now();
        compiler_barrier();
        const auto t1 = Clock::now();
        overheads.push_back(static_cast<std::int64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count()));
    }

    std::sort(overheads.begin(), overheads.end());
    ClockCalibration result;
    result.clock_resolution_ns = min_nonzero;
    result.empty_overhead_min_ns = overheads.empty() ? 0 : overheads.front();
    result.empty_overhead_max_ns = overheads.empty() ? 0 : overheads.back();
    result.empty_overhead_p50_ns = sort_and_nearest_rank(overheads, 0.50);
    result.empty_overhead_p95_ns = sort_and_nearest_rank(std::move(overheads), 0.95);
    return result;
}

struct WorkCounts {
    std::uint64_t executions{0};
    std::uint64_t fills{0};
    std::uint64_t trades{0};
    std::uint64_t depth_updates{0};
    std::uint64_t rejections{0};
    std::uint64_t private_events{0};
    std::uint64_t public_events{0};
    std::uint64_t same_side_depth_keys{0};
    std::uint64_t submissions{0};
    std::uint64_t ids_consumed{0};
    std::uint32_t incoming_remaining{0};

    constexpr bool operator==(const WorkCounts&) const noexcept = default;
};

[[nodiscard]] inline std::string work_counts_to_json(const WorkCounts& c)
{
    std::ostringstream oss;
    oss << "{\"executions\":" << c.executions << ",\"fills\":" << c.fills
        << ",\"trades\":" << c.trades << ",\"depth_updates\":" << c.depth_updates
        << ",\"rejections\":" << c.rejections << ",\"private_events\":" << c.private_events
        << ",\"public_events\":" << c.public_events
        << ",\"same_side_depth_keys\":" << c.same_side_depth_keys
        << ",\"submissions\":" << c.submissions << ",\"ids_consumed\":" << c.ids_consumed
        << ",\"incoming_remaining\":" << c.incoming_remaining << "}";
    return oss.str();
}

struct IdHistory {
    std::uint64_t local_seed_start{0};
    std::uint64_t local_seed_count{0};
    std::uint64_t remote_seed_start{0};
    std::uint64_t remote_seed_count{0};
    std::optional<std::uint64_t> first_incoming_id{};
    std::optional<std::uint64_t> last_incoming_id{};
};

[[nodiscard]] inline std::string id_history_to_json(const IdHistory& h)
{
    std::ostringstream oss;
    oss << "{\"local_seed_start\":" << h.local_seed_start
        << ",\"local_seed_count\":" << h.local_seed_count
        << ",\"remote_seed_start\":" << h.remote_seed_start
        << ",\"remote_seed_count\":" << h.remote_seed_count
        << ",\"first_incoming_id\":" << json_opt_u64(h.first_incoming_id)
        << ",\"last_incoming_id\":" << json_opt_u64(h.last_incoming_id) << "}";
    return oss.str();
}

enum class MeasurementMode : std::uint8_t {
    single_op,
    batched_mean,
    sustained,
};

[[nodiscard]] inline std::string_view measurement_mode_name(MeasurementMode mode) noexcept
{
    switch (mode) {
    case MeasurementMode::single_op:
        return "single_op";
    case MeasurementMode::batched_mean:
        return "batched_mean";
    case MeasurementMode::sustained:
        return "sustained";
    }
    return "unknown";
}

enum class BoundaryKind : std::uint8_t {
    ladder,
    book,
    exchange,
    observation,
    sustained,
};

[[nodiscard]] inline std::string_view boundary_name(BoundaryKind boundary) noexcept
{
    switch (boundary) {
    case BoundaryKind::ladder:
        return "ladder";
    case BoundaryKind::book:
        return "book";
    case BoundaryKind::exchange:
        return "exchange";
    case BoundaryKind::observation:
        return "observation";
    case BoundaryKind::sustained:
        return "sustained";
    }
    return "unknown";
}

enum class D080Kind : std::uint8_t {
    none,
    no_alloc_no_free,
    no_alloc_free_allowed,
};

struct CellMeta {
    std::string cell_id;
    std::string pair_key;
    std::string group;
    BoundaryKind boundary{BoundaryKind::book};
    std::string variant;
    std::string side;
    std::string params;
    MeasurementMode planned_mode{MeasurementMode::single_op};
    D080Kind d080{D080Kind::none};
    std::uint32_t price_levels{0};
    std::uint32_t total_orders{0};
    std::uint32_t fills_param{0};
    std::uint32_t levels_param{0};
    std::uint32_t remote_orders{0};
    std::uint32_t prior_history_len{0};
    std::uint64_t payload_bytes{0};
    std::string private_capacity_status{"n/a"};
    std::vector<std::string> notes;
};

}  // namespace gojupa::b1
