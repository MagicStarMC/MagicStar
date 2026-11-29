#ifndef MAGICSTAR_PACKET_ADAPTERS_P2193_TELEMETRY_ATTRIBUTES_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2193_TELEMETRY_ATTRIBUTES_H_

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P2168/P2168AttributeLayer.h"
#include "MagicStar/PacketAdapters/P2168/P2168LegacyTelemetry.h"
#include "MagicStar/PacketAdapters/P2193/P2193ItemRegistry.h"

namespace magicstar::packet_adapters {

[[nodiscard]] inline P2168TelemetryStatus ConvertP2225LegacyTelemetryToP2193(
    std::string_view body, const P2193ItemBinding* binding, std::string& output) {
  return detail::ProjectP2225LegacyTelemetry(body, 1000,
      [binding](std::int32_t id) -> std::optional<std::int32_t> {
        // Telemetry identifies registered items. The empty-stack sentinel has no name.
        if (binding && id != 0) return binding->ToTargetItemId(id);
        return std::nullopt;
      }, output);
}

[[nodiscard]] inline P2168AttributeLayerStatus
ConvertP2225AttributeLayerToP2193(std::string_view body, std::string& output) {
  return detail::ProjectP2225AttributeLayer(body,
      [](std::uint32_t kind, std::string_view name, std::string_view value, std::string& converted) {
        // The populated 2193 color grammar and live transition state need separate evidence.
        if (kind != 0 || value.front() == '\x02') return detail::AttributeProjection::kOmitted;
        detail::AppendLegacyEnvironmentAttribute(name, value, converted);
        // The legacy 2193 record always has the alignment kind and unsigned threshold.
        converted.append(2, '\0');
        return detail::AttributeProjection::kWritten;
      }, output);
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2193_TELEMETRY_ATTRIBUTES_H_
