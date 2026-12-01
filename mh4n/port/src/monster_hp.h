// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 G30vamv and the Caravan4URecomp contributors. Part of a MODIFIED version of 4u-native by khorne-hub.
//
// The life of the large monsters the hunter is fighting, for the Windows shell to draw over the game (read only: nothing here
// changes the game). Every frame the port's hook on sMhMain::frame reads the monsters of the game's sEnemy list (hooks.cpp,
// MonsterLifeStep) and hands their lives to Poll; the shell's present thread takes a Snapshot to draw. The monster that was hurt
// last is the one the panel follows.
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <vector>

namespace Port::MonsterHp {

// A monster's zones: each can be made to flinch again and again, and some can be broken.
constexpr int PART_COUNT = 8;
struct Part {
    std::int16_t flinch_left = 0, flinch_full = 0;  // damage still to take before it flinches, and from a full start
    std::int16_t break_left = 0, break_full = 0;    // the same for its next break (full <= 0: it does not break)
    std::uint8_t broken = 0;                        // times it was broken
    std::uint8_t breaks = 0;                        // times it can be broken
    std::uint8_t flinches = 0;
    std::uint16_t flinch_breaks = 0;  // one bit per stagger count that changes the part's model
};
using Parts = std::array<Part, PART_COUNT>;

struct BreakCount {
    int done = 0, total = 0;
};
inline BreakCount CountPartBreaks(const Part& part) {
    const auto reached = (1u << std::min<unsigned>(part.flinches + 1u, 16u)) - 1u;
    const unsigned flinch_breaks = part.flinch_breaks;
    BreakCount count{std::popcount(flinch_breaks & reached), std::popcount(flinch_breaks)};
    if (part.break_full > 0) {
        count.done += std::min(part.broken, part.breaks);
        count.total += part.breaks;
    }
    return count;
}

inline BreakCount CountBreaks(const Parts& parts) {
    BreakCount out;
    for (const Part& p : parts) {
        const auto count = CountPartBreaks(p);
        out.total += count.total;
        out.done += count.done;
    }
    return out;
}

// The zone hit since the last frame: the one that took the most (a flinch or a break fills its count up again), or -1.
inline int PartHit(const Parts& before, const Parts& now) {
    int found = -1, most = 0;
    for (int i = 0; i < PART_COUNT; ++i) {
        const Part& a = before[i];
        const Part& b = now[i];
        const int flinch = b.flinch_left > a.flinch_left ? a.flinch_left : a.flinch_left - b.flinch_left;
        const int breaking = b.broken > a.broken ? std::max<int>(a.break_left, 1)
                             : b.break_left < a.break_left ? a.break_left - b.break_left : 0;
        const int taken = std::max(flinch, breaking);
        if (taken > most) {
            most = taken;
            found = i;
        }
    }
    return found;
}

// How far a count has gone, 0..100 (-1: there is none).
inline int PartPercent(std::int16_t left, std::int16_t full) {
    if (full <= 0) return -1;
    return std::clamp((full - std::max<int>(left, 0)) * 100 / full, 0, 100);
}

inline int BreakPercent(const Part& part) {
    const auto count = CountPartBreaks(part);
    if (count.total == 0) return -1;
    if (count.done == count.total) return 100;
    if (part.break_full > 0 && part.broken < part.breaks) {
        return PartPercent(part.break_left, part.break_full);
    }
    const unsigned reached = (1u << std::min<unsigned>(part.flinches + 1u, 16u)) - 1u;
    const unsigned next = part.flinch_breaks & ~reached;
    const unsigned previous = part.flinch_breaks & reached;
    if (next == 0) return -1;
    const int first = previous ? static_cast<int>(std::bit_width(previous)) - 1 : 0;
    const int last = std::countr_zero(next);
    return ((static_cast<int>(part.flinches) - first) * 100 +
            std::max(0, PartPercent(part.flinch_left, part.flinch_full))) / (last - first);
}

// What one frame's read of a monster gives.
struct Sample {
    std::uint32_t actor = 0;  // the monster's object in the guest's memory (a key)
    std::uint32_t kind = 0;   // its row of the game's monster table
    std::int32_t hp = 0;
    std::int32_t max = 0;
    bool dead = false;
    float size_cm = 0.0f;  // as the guild card would write it (0: the game gives it none)
    int crown = 0;         // CROWN_*
    bool has_parts = false;
    Parts parts{};
};

// The game's size crowns (what 0x0068877c answers).
constexpr int CROWN_NONE = 0, CROWN_GOLD_LARGE = 1, CROWN_SILVER_LARGE = 2, CROWN_GOLD_SMALL = 3;

struct SizeAndCrown {
    float cm = 0.0f;
    int crown = CROWN_NONE;
};

// The kind a monster's size record is kept under (0x00ac9074): some variants count as their species.
inline std::uint32_t RecordKind(std::uint32_t kind) {
    switch (kind) {
    case 0x2b: case 0x71: return 0x2a;
    case 0x2d: case 0x70: return 0x13;
    case 0x4e: case 0x4f: case 0x75: return 0x4d;
    case 0x52: return 0x1f;
    case 0x61: return 0x1c;
    case 0x62: return 0x2c;
    case 0x72: return 0x30;
    case 0x73: return 0x28;
    case 0x77: return 0x63;
    case 0x78: return 0x5d;
    case 0x79: return 0x0b;
    case 0x7a: return 0x58;
    default: return kind;
    }
}

// The game's own arithmetic (0x0068877c): the monster's scale is kept as a whole percent; `base` is the species' size in cm
// and small / silver / gold the ratios its crowns start at (-1: it has none).
inline SizeAndCrown SizeOf(float base, float small, float silver, float gold, float scale) {
    SizeAndCrown out;
    if (!(base > 0.0f) || !(scale > 0.0f && scale < 10.0f)) return out;
    const float ratio = static_cast<float>(static_cast<std::uint16_t>(scale * 100.0f)) * 0.01f;
    out.cm = base * ratio;
    if (!(small >= 0.0f)) return out;
    if (ratio <= small) out.crown = CROWN_GOLD_SMALL;
    else if (gold <= ratio) out.crown = CROWN_GOLD_LARGE;
    else if (ratio >= silver) out.crown = CROWN_SILVER_LARGE;
    return out;
}

struct Entry {
    std::uint32_t actor = 0;
    std::uint32_t kind = 0;
    std::int32_t hp = 0;
    std::int32_t max = 0;
    bool dead = false;
    float size_cm = 0.0f;
    int crown = CROWN_NONE;
    bool has_parts = false;
    Parts parts{};
    int last_part = -1;       // the zone hit last (-1: none yet)
    double hit_at = 0.0;      // when its life last went down (seconds, steady clock; 0: never)
    double dead_at = 0.0;     // when it was first seen dead
    int order = 0;            // 1, 2, ... in the order the monsters were first seen
    // what the damage meter shows: every drop of its life since it was first seen is counted (whoever dealt it)
    std::int64_t total_damage = 0;
    int hits = 0;
    std::int32_t last_hit = 0;
    double first_hit_at = 0.0;                          // when its life first went down (0: never)
    std::vector<std::pair<double, std::int32_t>> recent;  // the hits of the last 10 seconds: (time, damage)
};

struct Snapshot {
    std::vector<Entry> list;
    std::uint32_t focus = 0;  // the monster that was hurt last (0: none)
    double now = 0.0;
};

namespace detail {
struct State {
    std::mutex mutex;
    std::vector<Entry> entries;
    std::uint32_t focus = 0;
    int next_order = 1;
};
inline State& S() {
    static State state;
    return state;
}
inline double Now() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
}  // namespace detail

// Off until the shell turns it on (the ini's monster_hp): the frame hook then reads nothing.
inline std::atomic<bool>& Enabled() {
    static std::atomic<bool> enabled{false};
    return enabled;
}

// Off unless the shell's monster_parts is on: the zones' tables are then not followed at all.
inline std::atomic<bool>& PartsWanted() {
    static std::atomic<bool> wanted{false};
    return wanted;
}

// How far down the panel at the top right reaches, in the game's 400x240 top screen (0: nothing is drawn there). The shell
// sets it as it draws; the hook that places the area map reads it.
inline std::atomic<float>& PanelBottom() {
    static std::atomic<float> bottom{0.0f};
    return bottom;
}

// Where the area map begins at the HUD's full size: its layers hang from y 16 (the "probe: top-screen object" lines), and a
// little is allowed for the art above that.
constexpr float MAP_TOP = 14.0f;

// How far the map goes down to stay under the panel, in the map's own pixels (what it is moved by is drawn at `scale`, about
// the top of the screen: a smaller HUD sits higher, and each of its pixels is a smaller one).
inline float MapDrop(float panel_bottom, float scale) {
    if (!(panel_bottom > 0.0f) || !(scale > 0.0f)) return 0.0f;
    return std::clamp((panel_bottom + 2.0f - scale * MAP_TOP) / scale, 0.0f, 200.0f);
}

// The monsters of this frame (all of them: the ones not in the list are gone).
inline void Poll(const std::vector<Sample>& samples) {
    const double now = detail::Now();
    auto& s = detail::S();
    std::lock_guard lock(s.mutex);
    std::vector<Entry> next;
    for (const Sample& sample : samples) {
        if (sample.actor == 0 || sample.max <= 0 || sample.hp < 0 || sample.hp > sample.max || next.size() >= 16) continue;
        Entry e;
        const auto old = std::find_if(s.entries.begin(), s.entries.end(), [&](const Entry& x) { return x.actor == sample.actor; });
        if (old != s.entries.end()) {
            e = *old;
            if (sample.hp < old->hp) {
                const std::int32_t dealt = old->hp - sample.hp;
                e.hit_at = now;
                s.focus = sample.actor;
                e.total_damage += dealt;
                ++e.hits;
                e.last_hit = dealt;
                if (e.first_hit_at == 0.0) e.first_hit_at = now;
                e.recent.emplace_back(now, dealt);
            }
            e.recent.erase(e.recent.begin(), std::find_if(e.recent.begin(), e.recent.end(), [&](const auto& h) { return now - h.first <= 10.0; }));
        } else {
            e.actor = sample.actor;
            e.order = s.next_order++;
            if (sample.hp < sample.max) {  // seen already hurt: it is the one being fought
                e.hit_at = now;
                s.focus = sample.actor;
            }
        }
        e.kind = sample.kind;
        e.hp = sample.hp;
        e.max = sample.max;
        if (sample.dead && !e.dead) e.dead_at = now;
        e.dead = sample.dead;
        e.size_cm = sample.size_cm;
        e.crown = sample.crown;
        if (e.has_parts && sample.has_parts) {
            const int hit = PartHit(e.parts, sample.parts);
            if (hit >= 0) e.last_part = hit;
        }
        e.has_parts = sample.has_parts;
        e.parts = sample.parts;
        // a monster that fell leaves the panel a few seconds later
        if (e.dead && now - e.dead_at > 6.0) continue;
        next.push_back(e);
    }
    s.entries = std::move(next);
    if (s.focus != 0 && std::none_of(s.entries.begin(), s.entries.end(), [&](const Entry& e) { return e.actor == s.focus; })) s.focus = 0;
    if (s.entries.empty()) s.next_order = 1;
}

inline Snapshot Take() {
    auto& s = detail::S();
    std::lock_guard lock(s.mutex);
    return Snapshot{s.entries, s.focus, detail::Now()};
}

}  // namespace Port::MonsterHp
