// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 G30vamv and the Caravan4URecomp contributors. Part of a MODIFIED version of 4u-native by khorne-hub.
//
// MH4U's key quests (the ones that bring out each star's urgent quest), by quest number: 40 of the village's (the
// caravan) and 53 of the Gathering Hall's. The list is Kiranico's (kiranico.com/en/mh4u/quest), checked against the
// game's own progression: the Gathering Hall's groups and the village's steps in its code ask for these same quests.
#pragma once

#include <algorithm>
#include <cstdint>
#include <iterator>

namespace Port {

inline constexpr std::uint16_t KEY_QUESTS[] = {
    // the village, 1 to 10 stars
    101, 102,
    201, 202, 203, 204, 209,
    303, 306, 309,
    402, 406, 411,
    505, 506, 509, 510, 511, 517,
    604, 605, 606,
    702, 715, 716,
    802, 803, 812, 819, 821,
    902, 904, 905, 907, 908, 909,
    1008,
    1250, 1251,  // the 2-star researches
    1450,        // the 4-star Gore Magala
    // the Gathering Hall, 1 to 10 (10000 + 100 * the star + the quest)
    10111, 10112, 10113, 10114,
    10212, 10213, 10214, 10215,
    10307, 10308, 10309, 10310, 10311,
    10407, 10408, 10409, 10410,
    10510, 10511, 10519, 10522, 10524,
    10602, 10603, 10604, 10605,
    10703, 10704, 10705, 10707,
    10801, 10802, 10803, 10804, 10805, 10820, 10821, 10822, 10823,
    10902, 10903, 10904, 10905, 10920, 10921, 10922, 10923, 10924, 10925,
    11002, 11004, 11006, 11008,
};

static_assert(std::size(KEY_QUESTS) == 93);

inline bool IsKeyQuest(std::uint32_t id) {
    return std::binary_search(std::begin(KEY_QUESTS), std::end(KEY_QUESTS), id);
}

}  // namespace Port
