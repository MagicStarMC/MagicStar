#pragma once

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#include "mc/common/SubClientId.h"

class NetworkIdentifier;
class Packet;

namespace magicstar {

class MagicStar;
struct LatestConnectionSelection;

namespace native {

struct BroadcastTerrainReuse;
struct PacketSend;

void DispatchLatestSend(
    MagicStar& plugin,
    NetworkIdentifier const& source,
    Packet const& packet,
    SubClientId recipientSubId,
    LatestConnectionSelection const& captured,
    PacketSend const& origin,
    BroadcastTerrainReuse terrain
);

} // namespace native
} // namespace magicstar
#endif
