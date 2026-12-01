// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 G30vamv and the Caravan4URecomp contributors.
#pragma once

#include <vector>

#include "mh4n/rooms.h"

namespace mh4n {
class Runtime;

struct LocalPlayGroup {
    rooms::MacAddress host{};
    rooms::MacAddress self{};
    std::vector<rooms::MacAddress> players;  // sorted, including self
    bool ready = true;  // false while connecting or without a complete player list
};

// Scheduler thread only, like the game's calls to nwm::UDS.
LocalPlayGroup GetLocalPlayGroup(Runtime& runtime);
}  // namespace mh4n
