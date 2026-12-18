#pragma once

#include "MagicStar/PacketAdapters/Common/LegacyDataDrivenUi.h"
#include "MagicStar/PacketAdapters/Preview/PreviewDataStore.h"

namespace magicstar::packet_adapters {

// Cloudburst's v924 codec is inherited through 1001. The action and control
// tags are VarUInts, while both update counters and dynamic property tags are LE32.
// Some historical Go serializers incorrectly widen the first two tags.
[[nodiscard]] inline bool ValidateLegacyDataStoreBatch(int protocol, std::string_view body) {
    preview_data_store::BatchLayout layout;
    return HasLegacyDataDrivenScreen(protocol) &&
           preview_data_store::InspectBatch(body, preview_wire::WireModel::P2225, layout);
}

[[nodiscard]] inline bool ValidateLegacyDataStoreUpdate(int protocol, std::string_view body) {
    if (!HasLegacyDataDrivenScreen(protocol)) return false;
    detail::P2225InventoryCursor cursor(body);
    return detail::ReadP2225DataStoreUpdate(cursor) && cursor.finished();
}

} // namespace magicstar::packet_adapters
