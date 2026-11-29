#pragma once

#include "MagicStar/PacketAdapters/Common/AdapterContract.h"
#include "MagicStar/PacketAdapters/Preview/PreviewWireModel.h"

#include <optional>
#include <string>
#include <string_view>

namespace magicstar::packet_adapters::preview_backend {

enum class PacketRoute {
    ModeledBody,
    NativeNegotiation,
    SourceOnlyPacket,
    TargetOnlyPacket,
    OutsideModeledDelta,
    UnsupportedDirection,
    UnsupportedProtocolPair,
};

struct PacketProjection {
    PacketRoute route;
    std::optional<preview_wire::BodyCheck> body;

    [[nodiscard]] explicit operator bool() const {
        return route == PacketRoute::ModeledBody && body && static_cast<bool>(*body);
    }
};

[[nodiscard]] PacketRoute ClassifyPacket(AdapterKey const& key) noexcept;

// An archive-level body result carries no native transport or admission authority.
// On successful projection, output owns the target bytes and may alias the input.
[[nodiscard]] PacketProjection ProjectPacket(
    AdapterKey const& key, std::string_view sourceBody, std::string& output);

} // namespace magicstar::packet_adapters::preview_backend
