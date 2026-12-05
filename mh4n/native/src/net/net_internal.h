// What the room client, the room server and the lobby client of native/src/net share.
#pragma once

#include <deque>
#include <string>

struct _ENetPeer;

namespace mh4n::rooms::detail {

/// enet_initialize, once per process (Azahar's Network::Init). False if the network library could not start.
bool EnsureEnet();

std::string PeerStats(const _ENetPeer* peer);

struct PeerHistory {
    void Sample(const _ENetPeer* peer);
    std::deque<std::string> samples;  ///< up to twelve consecutive one-second samples
};

}  // namespace mh4n::rooms::detail
