// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 G30vamv and the Caravan4URecomp contributors.
#pragma once

#include <utility>
#include <vector>

#include "mh4n/rooms.h"

namespace mh4n {
class Runtime;

struct LocalPlayGroup {
    u64 connection_id = 0;
    u64 revision = 0;
    rooms::MacAddress host{};
    rooms::MacAddress self{};
    std::vector<rooms::MacAddress> players;  // sorted, including self
    std::vector<std::pair<rooms::MacAddress, u16>> slots;  // live MAC-to-node mapping for diagnostics
    u16 occupied = 0;
    u8 total = 0;
    bool ready = true;  // false while connecting or without a complete player list
};

// Scheduler thread only, like the game's calls to nwm::UDS.
LocalPlayGroup GetLocalPlayGroup(Runtime& runtime);
}  // namespace mh4n
