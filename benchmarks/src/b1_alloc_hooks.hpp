#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace gojupa::b1 {

struct AllocCounters {
    std::uint64_t alloc_calls{0};
    std::uint64_t requested_bytes{0};
    std::uint64_t free_calls{0};
    std::uint64_t null_deletes{0};
    std::uint64_t array_alloc_calls{0};
    std::uint64_t aligned_alloc_calls{0};
    std::uint64_t sized_delete_calls{0};

    [[nodiscard]] AllocCounters operator-(const AllocCounters& rhs) const noexcept
    {
        return AllocCounters{
            .alloc_calls = alloc_calls - rhs.alloc_calls,
            .requested_bytes = requested_bytes - rhs.requested_bytes,
            .free_calls = free_calls - rhs.free_calls,
            .null_deletes = null_deletes - rhs.null_deletes,
            .array_alloc_calls = array_alloc_calls - rhs.array_alloc_calls,
            .aligned_alloc_calls = aligned_alloc_calls - rhs.aligned_alloc_calls,
            .sized_delete_calls = sized_delete_calls - rhs.sized_delete_calls,
        };
    }
};

[[nodiscard]] AllocCounters alloc_snapshot() noexcept;

class AllocScope {
public:
    AllocScope() noexcept : start_{alloc_snapshot()}
    {
    }

    [[nodiscard]] AllocCounters elapsed() const noexcept
    {
        return alloc_snapshot() - start_;
    }

private:
    AllocCounters start_;
};

struct AllocControlResult {
    std::string name;
    bool passed{false};
    AllocCounters counters;
    std::string error;
};

[[nodiscard]] std::vector<AllocControlResult> run_alloc_controls();
[[nodiscard]] bool run_d080_negative_control();

}  // namespace gojupa::b1
