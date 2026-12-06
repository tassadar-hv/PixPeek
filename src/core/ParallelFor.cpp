#include "ParallelFor.h"
#include <algorithm>
#include <atomic>
#include <windows.h>

namespace pixpeek {

namespace {

thread_local bool g_inWorker = false;

struct PoolState {
    SRWLOCK lock = SRWLOCK_INIT;
    CONDITION_VARIABLE cvWork = CONDITION_VARIABLE_INIT;
    CONDITION_VARIABLE cvDone = CONDITION_VARIABLE_INIT;

    HANDLE workers[ParallelPool::kMaxCores - 1]{};
    uint32_t workerCount = 0; // 0..3 (total active threads = workerCount + 1 caller)
    bool started = false;
    bool stopping = false;

    // Active job state (serialized by dispatchLock so only one ParallelFor runs at a time)
    uint64_t generation = 0;
    ParallelPool::RangeFn fn = nullptr;
    void* ctx = nullptr;
    int32_t rangesBegin[ParallelPool::kMaxCores]{};
    int32_t rangesEnd[ParallelPool::kMaxCores]{};
    uint32_t pendingWorkers = 0;

    SRWLOCK dispatchLock = SRWLOCK_INIT;
};

PoolState g_pool;

struct WorkerArg {
    uint32_t slot; // 1..3 (slot 0 is caller thread)
};

DWORD WINAPI WorkerProc(LPVOID param) {
    uint32_t slot = static_cast<WorkerArg*>(param)->slot;
    delete static_cast<WorkerArg*>(param);
    g_inWorker = true;

    uint64_t seenGen = 0;
    for (;;) {
        ParallelPool::RangeFn fn = nullptr;
        void* ctx = nullptr;
        int32_t b = 0, e = 0;

        AcquireSRWLockExclusive(&g_pool.lock);
        while (!g_pool.stopping && g_pool.generation == seenGen) {
            SleepConditionVariableSRW(&g_pool.cvWork, &g_pool.lock, INFINITE, 0);
        }
        if (g_pool.stopping) {
            ReleaseSRWLockExclusive(&g_pool.lock);
            break;
        }
        seenGen = g_pool.generation;
        fn = g_pool.fn;
        ctx = g_pool.ctx;
        b = g_pool.rangesBegin[slot];
        e = g_pool.rangesEnd[slot];
        ReleaseSRWLockExclusive(&g_pool.lock);

        if (fn && e > b) {
            fn(ctx, b, e);
        }

        AcquireSRWLockExclusive(&g_pool.lock);
        if (g_pool.pendingWorkers > 0) {
            --g_pool.pendingWorkers;
            if (g_pool.pendingWorkers == 0) {
                WakeConditionVariable(&g_pool.cvDone);
            }
        }
        ReleaseSRWLockExclusive(&g_pool.lock);
    }

    g_inWorker = false;
    return 0;
}

void EnsureStartedLocked() {
    if (g_pool.started) return;
    uint32_t total = ParallelPool::ComputeThreadBudget();
    uint32_t wantWorkers = (total > 1u) ? (total - 1u) : 0u;

    g_pool.stopping = false;
    g_pool.workerCount = 0;
    for (uint32_t i = 0; i < wantWorkers; ++i) {
        auto* arg = new WorkerArg{ i + 1u };
        HANDLE h = CreateThread(nullptr, 0, WorkerProc, arg, 0, nullptr);
        if (h) {
            g_pool.workers[g_pool.workerCount++] = h;
        } else {
            delete arg;
        }
    }
    g_pool.started = true;
}

} // namespace

uint32_t ParallelPool::ComputeThreadBudget() noexcept {
    SYSTEM_INFO si{};
    GetSystemInfo(&si);
    uint32_t hw = si.dwNumberOfProcessors > 0 ? si.dwNumberOfProcessors : 1u;
    uint32_t target = (hw > 1u) ? (hw - 1u) : 1u;
    return std::min<uint32_t>(ParallelPool::kMaxCores, target);
}

void ParallelPool::Run(int32_t begin, int32_t end, int32_t minParallelSpan, RangeFn fn, void* ctx) {
    if (!fn || end <= begin) return;
    if (g_inWorker || (end - begin) < minParallelSpan) {
        fn(ctx, begin, end);
        return;
    }

    // Only one ParallelFor active at a time; if another thread is already running one, run inline
    if (!TryAcquireSRWLockExclusive(&g_pool.dispatchLock)) {
        fn(ctx, begin, end);
        return;
    }

    AcquireSRWLockExclusive(&g_pool.lock);
    EnsureStartedLocked();
    uint32_t wCount = g_pool.workerCount;
    if (wCount == 0) {
        ReleaseSRWLockExclusive(&g_pool.lock);
        ReleaseSRWLockExclusive(&g_pool.dispatchLock);
        fn(ctx, begin, end);
        return;
    }

    uint32_t threads = wCount + 1u;
    int32_t total = end - begin;
    for (uint32_t t = 0; t < threads; ++t) {
        g_pool.rangesBegin[t] = begin + static_cast<int32_t>((static_cast<int64_t>(total) * t) / threads);
        g_pool.rangesEnd[t]   = begin + static_cast<int32_t>((static_cast<int64_t>(total) * (t + 1u)) / threads);
    }
    g_pool.fn = fn;
    g_pool.ctx = ctx;
    g_pool.pendingWorkers = wCount;
    ++g_pool.generation;
    int32_t myBegin = g_pool.rangesBegin[0];
    int32_t myEnd = g_pool.rangesEnd[0];
    WakeAllConditionVariable(&g_pool.cvWork);
    ReleaseSRWLockExclusive(&g_pool.lock);

    // Caller thread executes slice 0 immediately (zero wasted core!)
    if (myEnd > myBegin) {
        fn(ctx, myBegin, myEnd);
    }

    AcquireSRWLockExclusive(&g_pool.lock);
    while (g_pool.pendingWorkers > 0) {
        SleepConditionVariableSRW(&g_pool.cvDone, &g_pool.lock, INFINITE, 0);
    }
    g_pool.fn = nullptr;
    g_pool.ctx = nullptr;
    ReleaseSRWLockExclusive(&g_pool.lock);

    ReleaseSRWLockExclusive(&g_pool.dispatchLock);
}

void ParallelPool::Shutdown() {
    AcquireSRWLockExclusive(&g_pool.dispatchLock);
    HANDLE toJoin[kMaxCores - 1]{};
    uint32_t count = 0;

    AcquireSRWLockExclusive(&g_pool.lock);
    if (g_pool.started) {
        g_pool.stopping = true;
        count = g_pool.workerCount;
        for (uint32_t i = 0; i < count; ++i) {
            toJoin[i] = g_pool.workers[i];
            g_pool.workers[i] = nullptr;
        }
        g_pool.workerCount = 0;
        g_pool.started = false;
        WakeAllConditionVariable(&g_pool.cvWork);
    }
    ReleaseSRWLockExclusive(&g_pool.lock);

    if (count > 0) {
        WaitForMultipleObjects(count, toJoin, TRUE, 3000);
        for (uint32_t i = 0; i < count; ++i) {
            if (toJoin[i]) CloseHandle(toJoin[i]);
        }
    }
    ReleaseSRWLockExclusive(&g_pool.dispatchLock);
}

} // namespace pixpeek
