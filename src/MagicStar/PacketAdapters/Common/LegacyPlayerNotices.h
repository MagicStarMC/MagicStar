#pragma once

#include "MagicStar/Common/PacketCursor.h"
#include "MagicStar/PacketAdapters/Common/LegacyDisplayNotices.h"
#include "MagicStar/PacketAdapters/P1001/P1001ServerNotifications.h"
#include "MagicStar/PacketAdapters/P121/P121Protocol.h"
#include "MagicStar/PacketAdapters/P2193/P2193PlayerAppearance.h"
#include "MagicStar/PacketAdapters/P2193/P2193PlayerControls.h"
#include "MagicStar/PacketAdapters/P2225/P2225Collections.h"
#include "MagicStar/PacketAdapters/P2225/P2225ContainerNameReader.h"
#include "MagicStar/PacketAdapters/P975/P975Environment.h"

namespace magicstar::packet_adapters {

// Native server notifications only. The older releases agree on the wire
// layouts below except at the gophertunnel version boundaries noted inline.
[[nodiscard]] inline bool ProjectLegacyPlayerNotice(
    int protocol, std::uint32_t id, std::string_view body, std::string& output, std::uint64_t recipient) {
    if (protocol != 975 && protocol != 944 && protocol != 924 && !P121ReadinessBit(protocol)) return false;
    if (body.size() > kP975GameplayBodyBudget) return false;
    switch (id) {
    case 22: { // AddPainting
        detail::PacketCursor cursor(body);
        if (cursor.signed64() == 0 || cursor.var64() == 0) return false;
        for (int i = 0; i < 3; ++i) cursor.finiteFloat();
        const auto direction = cursor.signed32();
        const auto motif = cursor.readString();
        if (!cursor.finished() || direction < 0 || direction > 3 || motif.empty() ||
            motif.size() > 256 || motif.find('\0') != std::string_view::npos) return false;
        break;
    }
    case 38: // HurtArmor uses a signed varlong mask through 1001.
    case 325:
    case 326:
        // Overrides appeared at 786, but v1.45.0–v1.50.0 require a runtime ID.
        // The source only supplies the unique ID used from v1.51.0 onward.
        if ((id == 325 && protocol < 859) || (id == 326 && protocol < 800)) return false;
        return PrepareP1001Notification(id, body, output) == P1001NotificationStatus::Converted;
    case 74: {
        if (InspectP2193BossEvent(body) != P2193BossEventKind::Notification ||
            ConvertP2225BossBodyToP975(body, output) != P975EnvironmentStatus::Converted) return false;
        if (protocol < 776) {
            // Before v1.44.0 there is just one title. Prefer the filtered
            // title when supplied, since the client cannot select it.
            detail::PacketCursor cursor(output);
            cursor.var64();
            const auto action = cursor.var32();
            if (action == 0 || action == 5) {
                const auto title = cursor.offset();
                cursor.string();
                const auto filtered = cursor.offset();
                if (cursor.readString().empty()) output.erase(filtered, cursor.offset() - filtered);
                else output.erase(title, filtered - title);
            }
        }
        return true;
    }
    case 64:
    case 75:
    case 139:
        if (!ValidateP2193PlayerControlNotification(id, body, recipient)) return false;
        break;
    case 118: {
        detail::PacketCursor cursor(body);
        if (cursor.byte() > 2) return false;
        cursor.signed64();
        for (int i = 0; i < 3; ++i) cursor.finiteFloat();
        if (cursor.readString().empty()) return false;
        if (cursor.boolean()) cursor.string(); // Opaque, length-prefixed Molang variables.
        if (!cursor.finished()) return false;
        break;
    }
    case 152: {
        // A native EmoteList can describe another player in the same world.
        const auto emotes = ReadP2225EmoteList(body);
        if (!emotes || emotes->runtime_id == 0) return false;
        break;
    }
    case 164: {
        if (PrepareP1001Notification(id, body, output) != P1001NotificationStatus::Converted) return false;
        if (protocol < 898) {
            // Through v1.51.1 the action is LE32, with clear=1 and add=2.
            detail::PacketCursor cursor(output);
            const auto action = cursor.readString() == "cleardebugmarkers" ? 1 : 2;
            output.replace(0, cursor.offset(), 4, '\0');
            output[0] = static_cast<char>(action);
        }
        return true;
    }
    case 308: {
        // The older byte-based HUD is handled by ConvertP2225SetHudToP776.
        if (protocol < 786) return false;
        detail::PacketCursor cursor(body);
        const auto count = cursor.count(cursor.var32(), 1);
        if (count > 64) return false;
        for (std::uint32_t i = 0; i < count; ++i) {
            const auto element = cursor.signed32();
            if (element < 0 || element > 12) return false;
        }
        const auto visibility = cursor.signed32();
        if (!cursor.finished() || visibility < 0 || visibility > 1) return false;
        break;
    }
    case 317: { // ContainerRegistryCleanup
        if (protocol < 729) return false;
        detail::P2225InventoryCursor cursor(body);
        const auto lastName = protocol < 944 ? 63 : 66;
        bool supported = true;
        if (!detail::VisitP2225ContainerCleanup(cursor, [&](const P2225FullContainerNameView& container) {
                supported &= container.name <= lastName;
            }) || !supported) return false;
        break;
    }
    case 318: { // MovementEffect
        if (protocol < 748) return false;
        detail::PacketCursor cursor(body);
        if (cursor.var64() == 0 || cursor.signed32() != 0) return false; // Only GlideBoost through 975.
        cursor.signed32(); // BDS uses ZigZag for the duration, including negative values.
        cursor.var64();
        if (!cursor.finished()) return false;
        break;
    }
    default:
        return ProjectLegacyDisplayNotice(protocol, id, body, output);
    }
    output.assign(body);
    return true;
}

} // namespace magicstar::packet_adapters
