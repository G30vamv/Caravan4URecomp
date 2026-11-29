// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 G30vamv and the Caravan4URecomp contributors. Part of a MODIFIED version of 4u-native by khorne-hub.
// Our own code, written from: clock.h, scheduler_test.cpp, determinism_test.cpp and kernel_usage.md.

#include "mh4n/clock.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <limits>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include "deterministic.h"

namespace mh4n {
namespace {

s64 AddHostTime(s64 base, u64 delta) {
    const u64 room = static_cast<u64>(std::numeric_limits<s64>::max()) - static_cast<u64>(base);
    if (delta > room) {
        return std::numeric_limits<s64>::max();
    }
    return static_cast<s64>(static_cast<u64>(base) + delta);
}

#ifdef _WIN32
// The last stretch of a wait that is spun instead of slept: the high-resolution timer wakes in steps of about half a
// millisecond, so a sleep to the very end would often be that late.
constexpr long long kDefaultSpinUs = 500;
constexpr DWORD kHighResolutionTimer = 0x00000002;  // CREATE_WAITABLE_TIMER_HIGH_RESOLUTION (Windows 10 1803)

// One timer a thread that waits (null on a Windows too old for it: the thread then waits as before).
struct ThreadTimer {
    HANDLE handle = CreateWaitableTimerExW(nullptr, nullptr, kHighResolutionTimer, TIMER_ALL_ACCESS);
    ~ThreadTimer() {
        if (handle) CloseHandle(handle);
    }
};
#endif

}  // namespace

// Windows: libc++'s timed wait is in whole milliseconds, so the end of a wait became waits of 0 ms repeated until the time
// came: about a core spent doing nothing at 60 game frames a second (measured 2026-11-28). Here the thread sleeps on a
// high-resolution waitable timer and on an event that Notify sets, and spins only over the last stretch.
// MH4N_WAIT_SPIN_US sets that stretch in microseconds; a negative value brings the old wait back (to compare the two).
struct SteadyTimeSource::HostWaits {
#ifdef _WIN32
    static constexpr std::size_t kSlots = 8;  // the variables that have had a timed wait (the program has two)
    struct Slot {
        std::atomic<const std::condition_variable*> cv{nullptr};
        HANDLE event = nullptr;  // set once, before `cv` is published
    };
    std::array<Slot, kSlots> slots;
    std::mutex adding;
    std::chrono::nanoseconds spin{std::chrono::microseconds(kDefaultSpinUs)};

    HostWaits() {
        if (const char* text = std::getenv("MH4N_WAIT_SPIN_US")) {
            spin = std::chrono::microseconds(std::clamp(std::atoll(text), -1ll, 100000ll));
        }
    }
    ~HostWaits() {
        for (Slot& slot : slots) {
            if (slot.event) CloseHandle(slot.event);
        }
    }
    HANDLE Find(const std::condition_variable* cv) const {
        for (const Slot& slot : slots) {
            if (slot.cv.load(std::memory_order_acquire) == cv) return slot.event;
        }
        return nullptr;
    }
    // Called with the waiter's mutex held, before its predicate is read: whoever changes what the predicate reads does it
    // under that mutex afterwards, and so finds the event.
    HANDLE Add(const std::condition_variable* cv) {
        if (HANDLE event = Find(cv)) return event;
        std::lock_guard lock(adding);
        for (Slot& slot : slots) {
            if (slot.cv.load(std::memory_order_relaxed) == nullptr) {
                slot.event = CreateEventW(nullptr, FALSE, FALSE, nullptr);  // resets itself; stays set until a wait takes it
                if (!slot.event) return nullptr;
                slot.cv.store(cv, std::memory_order_release);
                return slot.event;
            }
        }
        return nullptr;
    }
#endif
};

SteadyTimeSource::SteadyTimeSource() : epoch_(std::chrono::steady_clock::now()), waits_(std::make_unique<HostWaits>()) {}
SteadyTimeSource::~SteadyTimeSource() = default;

void SteadyTimeSource::Notify(std::condition_variable& cv) {
    cv.notify_one();
#ifdef _WIN32
    if (HANDLE event = waits_->Find(&cv)) SetEvent(event);
#endif
}

s64 SteadyTimeSource::NowNs() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now() - epoch_).count();
}

bool SteadyTimeSource::WaitUntil(std::condition_variable& cv, std::unique_lock<std::mutex>& lock,
                                 std::optional<s64> deadline_ns, const std::function<bool()>& pred) {
    if (deadline_ns) {
        const auto room = std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::time_point::max() - epoch_).count();
        const auto deadline = epoch_ + std::chrono::nanoseconds(std::clamp(*deadline_ns, s64{0}, room));
#ifdef _WIN32
        if (waits_->spin.count() >= 0) {
            thread_local ThreadTimer timer;
            const HANDLE event = timer.handle ? waits_->Add(&cv) : nullptr;
            while (event && !pred()) {
                const auto sleep = deadline - std::chrono::steady_clock::now() - waits_->spin;
                if (sleep <= std::chrono::nanoseconds(0)) break;  // the last stretch: below, as before
                LARGE_INTEGER due;  // from now, in steps of 100 ns
                due.QuadPart = -std::max<long long>(1, std::chrono::duration_cast<std::chrono::nanoseconds>(sleep).count() / 100);
                if (!SetWaitableTimer(timer.handle, &due, 0, nullptr, nullptr, FALSE)) break;
                const HANDLE both[2] = {event, timer.handle};
                lock.unlock();
                const DWORD woke = WaitForMultipleObjects(2, both, FALSE, INFINITE);
                lock.lock();
                if (woke == WAIT_FAILED) break;
            }
        }
#endif
        return cv.wait_until(lock, deadline, pred);
    }
    cv.wait(lock, pred);
    return true;
}

bool ManualTimeSource::WaitUntil(std::condition_variable& cv, std::unique_lock<std::mutex>& lock,
                                 std::optional<s64> deadline_ns, const std::function<bool()>& pred) {
    if (!deadline_ns) {
        cv.wait(lock, pred);
        return true;
    }
    if (!pred() && NowNs() < *deadline_ns) {
        lock.unlock();
        Set(*deadline_ns);
        lock.lock();
    }
    return pred();
}

void ManualTimeSource::Advance(s64 ns) {
    Set(AddHostTime(NowNs(), static_cast<u64>(std::max(ns, s64{0}))));
}

void ManualTimeSource::Set(s64 ns) {
    s64 previous = now_.load(std::memory_order_relaxed);
    while (previous < ns &&
           !now_.compare_exchange_weak(previous, ns, std::memory_order_release, std::memory_order_relaxed)) {
    }
    if (hook_) {
        hook_();
    }
}

GameClock::GameClock(TimeSource& source)
    : source_(source), base_host_ns_(dynamic_cast<VirtualTimeSource*>(&source) ? 0 : source.NowNs()) {}

u64 GameClock::NowLocked() const {
    u64 tick = base_ticks_;
    if (running_) {
        const s64 now = source_.NowNs();
        if (now > base_host_ns_) {
            tick += NsToTicks(static_cast<u64>(now) - static_cast<u64>(base_host_ns_));
        }
    }
    return limit_ ? std::min(tick, *limit_) : tick;
}

u64 GameClock::Now() const {
    std::lock_guard lock(mutex_);
    return NowLocked();
}

void GameClock::Snapshot() {
    const s64 now = source_.NowNs();
    if (running_ && now > base_host_ns_) {
        base_ticks_ += NsToTicks(static_cast<u64>(now) - static_cast<u64>(base_host_ns_));
        if (limit_) {
            base_ticks_ = std::min(base_ticks_, *limit_);
        }
    }
    base_host_ns_ = now;
}

void GameClock::Pause() {
    {
        std::lock_guard lock(mutex_);
        if (!running_) {
            return;
        }
        Snapshot();
        running_ = false;
    }
    Notify();
}

void GameClock::Resume() {
    {
        std::lock_guard lock(mutex_);
        if (running_) {
            return;
        }
        Snapshot();
        running_ = true;
    }
    Notify();
}

bool GameClock::Paused() const {
    std::lock_guard lock(mutex_);
    return !running_;
}

void GameClock::Hold(u64 until_tick) {
    {
        std::lock_guard lock(mutex_);
        const u64 limit = std::max(until_tick, NowLocked());
        if (limit_ == limit) {
            return;
        }
        if (limit_ && NowLocked() == *limit_) {
            Snapshot();
        }
        limit_ = limit;
    }
    Notify();
}

void GameClock::ReleaseHold() {
    {
        std::lock_guard lock(mutex_);
        if (!limit_) {
            return;
        }
        if (NowLocked() == *limit_) {
            Snapshot();
        }
        limit_.reset();
    }
    Notify();
}

std::optional<s64> GameClock::HostNsFor(u64 tick) const {
    std::lock_guard lock(mutex_);
    if (tick <= NowLocked()) {
        return source_.NowNs();
    }
    if (!running_ || (limit_ && tick > *limit_)) {
        return std::nullopt;
    }
    return AddHostTime(base_host_ns_, TicksToNsCeil(tick - base_ticks_));
}

std::optional<u64> GameClock::HeldAt() const {
    std::lock_guard lock(mutex_);
    return limit_;
}

void GameClock::SetChangeCallback(std::function<void()> callback) {
    std::lock_guard lock(mutex_);
    on_change_ = std::move(callback);
}

void GameClock::Notify() {
    std::function<void()> callback;
    {
        std::lock_guard lock(mutex_);
        callback = on_change_;
    }
    if (callback) {
        callback();
    }
}

}  // namespace mh4n
