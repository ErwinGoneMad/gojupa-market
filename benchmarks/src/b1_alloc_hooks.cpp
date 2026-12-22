#include "b1_alloc_hooks.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <new>

namespace {

gojupa::b1::AllocCounters g_counters{};
thread_local bool g_in_hook = false;

class HookGuard {
public:
    HookGuard() noexcept : entered_{!g_in_hook}
    {
        if (entered_) {
            g_in_hook = true;
        }
    }

    ~HookGuard() noexcept
    {
        if (entered_) {
            g_in_hook = false;
        }
    }

    HookGuard(const HookGuard&) = delete;
    HookGuard& operator=(const HookGuard&) = delete;
    HookGuard(HookGuard&&) = delete;
    HookGuard& operator=(HookGuard&&) = delete;

    [[nodiscard]] bool active() const noexcept
    {
        return entered_;
    }

private:
    bool entered_{false};
};

[[nodiscard]] std::size_t normalize_alignment(std::size_t alignment) noexcept
{
    std::size_t normalized = std::max(alignment, sizeof(void*));
    if ((normalized & (normalized - 1U)) != 0U) {
        std::size_t power = sizeof(void*);
        while (power < normalized) {
            power <<= 1U;
        }
        normalized = power;
    }
    return normalized;
}

[[nodiscard]] void* alloc_ordinary(std::size_t size, bool is_array) noexcept
{
    const HookGuard guard;
    if (guard.active()) {
        g_counters.alloc_calls += 1U;
        g_counters.requested_bytes += static_cast<std::uint64_t>(size);
        if (is_array) {
            g_counters.array_alloc_calls += 1U;
        }
    }
    const std::size_t alloc_size = size == 0U ? 1U : size;
    return std::malloc(alloc_size);
}

[[nodiscard]] void* alloc_aligned(std::size_t size, std::align_val_t align, bool is_array) noexcept
{
    const HookGuard guard;
    if (guard.active()) {
        g_counters.alloc_calls += 1U;
        g_counters.requested_bytes += static_cast<std::uint64_t>(size);
        g_counters.aligned_alloc_calls += 1U;
        if (is_array) {
            g_counters.array_alloc_calls += 1U;
        }
    }
    const std::size_t alloc_size = size == 0U ? 1U : size;
    const std::size_t effective_align = normalize_alignment(static_cast<std::size_t>(align));
    void* ptr = nullptr;
    if (::posix_memalign(&ptr, effective_align, alloc_size) != 0) {
        return nullptr;
    }
    return ptr;
}

void dealloc_ptr(void* ptr, bool is_sized) noexcept
{
    const HookGuard guard;
    if (ptr == nullptr) {
        if (guard.active()) {
            g_counters.null_deletes += 1U;
        }
        return;
    }
    if (guard.active()) {
        g_counters.free_calls += 1U;
        if (is_sized) {
            g_counters.sized_delete_calls += 1U;
        }
    }
    std::free(ptr);
}

[[gnu::noinline]] void consume_ptr(void* ptr) noexcept
{
    __asm__ __volatile__("" : "+r"(ptr) : : "memory");
}

struct OrdinaryProbe {
    std::uint64_t a{0};
    std::uint64_t b{0};
    std::uint64_t c{0};
    std::uint64_t d{0};
};

struct alignas(64) OverAlignedProbe {
    std::uint64_t words[8]{};
};

[[gnu::noinline]] OrdinaryProbe* make_ordinary_probe()
{
    return new OrdinaryProbe{};
}

[[gnu::noinline]] void destroy_ordinary_probe(OrdinaryProbe* ptr) noexcept
{
    delete ptr;
}

[[gnu::noinline]] std::uint64_t* make_array_probe(std::size_t count)
{
    return new std::uint64_t[count]{};
}

[[gnu::noinline]] void destroy_array_probe(std::uint64_t* ptr) noexcept
{
    delete[] ptr;
}

[[gnu::noinline]] OverAlignedProbe* make_aligned_probe()
{
    return new OverAlignedProbe{};
}

[[gnu::noinline]] void destroy_aligned_probe(OverAlignedProbe* ptr) noexcept
{
    delete ptr;
}

[[gnu::noinline]] void* make_sized_probe(std::size_t bytes)
{
    return ::operator new(bytes);
}

[[gnu::noinline]] void destroy_sized_probe(void* ptr, std::size_t bytes) noexcept
{
    ::operator delete(ptr, bytes);
}

}  // namespace

// All 20 global C++23 replaceable operator new/delete overloads.
void* operator new(std::size_t size)
{
    if (void* ptr = alloc_ordinary(size, false)) {
        return ptr;
    }
    throw std::bad_alloc{};
}

void* operator new[](std::size_t size)
{
    if (void* ptr = alloc_ordinary(size, true)) {
        return ptr;
    }
    throw std::bad_alloc{};
}

void* operator new(std::size_t size, const std::nothrow_t&) noexcept
{
    return alloc_ordinary(size, false);
}

void* operator new[](std::size_t size, const std::nothrow_t&) noexcept
{
    return alloc_ordinary(size, true);
}

void* operator new(std::size_t size, std::align_val_t align)
{
    if (void* ptr = alloc_aligned(size, align, false)) {
        return ptr;
    }
    throw std::bad_alloc{};
}

void* operator new[](std::size_t size, std::align_val_t align)
{
    if (void* ptr = alloc_aligned(size, align, true)) {
        return ptr;
    }
    throw std::bad_alloc{};
}

void* operator new(std::size_t size, std::align_val_t align, const std::nothrow_t&) noexcept
{
    return alloc_aligned(size, align, false);
}

void* operator new[](std::size_t size, std::align_val_t align, const std::nothrow_t&) noexcept
{
    return alloc_aligned(size, align, true);
}

void operator delete(void* ptr) noexcept
{
    dealloc_ptr(ptr, false);
}

void operator delete[](void* ptr) noexcept
{
    dealloc_ptr(ptr, false);
}

void operator delete(void* ptr, const std::nothrow_t&) noexcept
{
    dealloc_ptr(ptr, false);
}

void operator delete[](void* ptr, const std::nothrow_t&) noexcept
{
    dealloc_ptr(ptr, false);
}

void operator delete(void* ptr, std::size_t) noexcept
{
    dealloc_ptr(ptr, true);
}

void operator delete[](void* ptr, std::size_t) noexcept
{
    dealloc_ptr(ptr, true);
}

void operator delete(void* ptr, std::align_val_t) noexcept
{
    dealloc_ptr(ptr, false);
}

void operator delete[](void* ptr, std::align_val_t) noexcept
{
    dealloc_ptr(ptr, false);
}

void operator delete(void* ptr, std::align_val_t, const std::nothrow_t&) noexcept
{
    dealloc_ptr(ptr, false);
}

void operator delete[](void* ptr, std::align_val_t, const std::nothrow_t&) noexcept
{
    dealloc_ptr(ptr, false);
}

void operator delete(void* ptr, std::size_t, std::align_val_t) noexcept
{
    dealloc_ptr(ptr, true);
}

void operator delete[](void* ptr, std::size_t, std::align_val_t) noexcept
{
    dealloc_ptr(ptr, true);
}

namespace gojupa::b1 {

AllocCounters alloc_snapshot() noexcept
{
    return g_counters;
}

std::vector<AllocControlResult> run_alloc_controls()
{
    std::vector<AllocControlResult> results;
    results.reserve(5);

    {
        std::uint64_t acc = 0;
        const AllocScope scope;
        for (std::uint64_t i = 0; i < 64U; ++i) {
            acc += i;
        }
        __asm__ __volatile__("" : "+r"(acc) : : "memory");
        const AllocCounters delta = scope.elapsed();
        const bool ok =
            delta.alloc_calls == 0U && delta.requested_bytes == 0U && delta.free_calls == 0U;
        results.push_back(AllocControlResult{
            .name = "zero_work",
            .passed = ok,
            .counters = delta,
            .error = ok ? "" : "expected zero alloc/bytes/free in zero_work",
        });
    }

    {
        const AllocScope scope;
        OrdinaryProbe* ptr = make_ordinary_probe();
        consume_ptr(ptr);
        destroy_ordinary_probe(ptr);
        const AllocCounters delta = scope.elapsed();
        const bool ok = delta.alloc_calls >= 1U && delta.requested_bytes >= sizeof(OrdinaryProbe) &&
                        delta.free_calls >= 1U;
        results.push_back(AllocControlResult{
            .name = "positive_ordinary",
            .passed = ok,
            .counters = delta,
            .error = ok ? "" : "ordinary new/delete not captured",
        });
    }

    {
        constexpr std::size_t kCount = 16U;
        const AllocScope scope;
        std::uint64_t* ptr = make_array_probe(kCount);
        consume_ptr(ptr);
        destroy_array_probe(ptr);
        const AllocCounters delta = scope.elapsed();
        const bool ok = delta.array_alloc_calls >= 1U && delta.free_calls >= 1U;
        results.push_back(AllocControlResult{
            .name = "positive_array",
            .passed = ok,
            .counters = delta,
            .error = ok ? "" : "array new[]/delete[] not captured",
        });
    }

    {
        const AllocScope scope;
        OverAlignedProbe* ptr = make_aligned_probe();
        consume_ptr(ptr);
        destroy_aligned_probe(ptr);
        const AllocCounters delta = scope.elapsed();
        const bool ok = delta.aligned_alloc_calls >= 1U && delta.free_calls >= 1U;
        results.push_back(AllocControlResult{
            .name = "positive_aligned",
            .passed = ok,
            .counters = delta,
            .error = ok ? "" : "aligned new/delete not captured",
        });
    }

    {
        constexpr std::size_t kBytes = 32U;
        const AllocScope scope;
        void* ptr = make_sized_probe(kBytes);
        consume_ptr(ptr);
        destroy_sized_probe(ptr, kBytes);
        const AllocCounters delta = scope.elapsed();
        const bool ok = delta.alloc_calls >= 1U && delta.requested_bytes >= kBytes &&
                        delta.sized_delete_calls >= 1U && delta.free_calls >= 1U;
        results.push_back(AllocControlResult{
            .name = "positive_sized_delete",
            .passed = ok,
            .counters = delta,
            .error = ok ? "" : "sized operator delete(ptr, size) not captured",
        });
    }

    return results;
}

bool run_d080_negative_control()
{
    const AllocScope scope;
    int* leaked_then_freed = new int(1);
    consume_ptr(leaked_then_freed);
    delete leaked_then_freed;
    const AllocCounters delta = scope.elapsed();
    // D080 forbids alloc_calls > 0; catching it proves the D080 check rejects allocations.
    return delta.alloc_calls > 0U;
}

}  // namespace gojupa::b1
