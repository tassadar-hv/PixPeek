#pragma once

#include <cstdint>

namespace pixpeek {

class ParallelPool {
public:
    static constexpr uint32_t kMaxCores = 64;

    using RangeFn = void (*)(void* ctx, int32_t begin, int32_t end);

    // Executes fn(ctx, b, e) over [begin, end) dynamically across max(1, CPU_cores - 1) threads
    // (calling thread + lazy workers, leaving 1 core free for the OS).
    static void Run(int32_t begin, int32_t end, int32_t minParallelSpan, RangeFn fn, void* ctx);

    // Returns active parallel thread budget = clamp(hw - 1, 1, kMaxCores).
    static uint32_t ComputeThreadBudget() noexcept;

    // Cleanly stops worker threads when returning to idle resident mode (0 threads, 0 extra RAM).
    static void Shutdown();
};

template <typename Fn>
inline void ParallelFor(int32_t begin, int32_t end, int32_t minParallelSpan, Fn&& fn) {
    if (end <= begin) return;
    if (end - begin < minParallelSpan) {
        fn(begin, end);
        return;
    }
    auto trampoline = [](void* p, int32_t b, int32_t e) {
        (*static_cast<Fn*>(p))(b, e);
    };
    ParallelPool::Run(begin, end, minParallelSpan, trampoline, &fn);
}

} // namespace pixpeek
