#include "MagicStar/PacketAdapters/Preview/PreviewBackendProjection.h"

#include "MagicStar/PacketAdapters/Preview/PreviewBlockPassenger.h"
#include "MagicStar/PacketAdapters/Preview/PreviewBoundedCollections.h"
#include "MagicStar/PacketAdapters/Preview/PreviewChatAttributes.h"
#include "MagicStar/PacketAdapters/Preview/PreviewCommandEditors.h"
#include "MagicStar/PacketAdapters/Preview/PreviewConnectionControls.h"
#include "MagicStar/PacketAdapters/Preview/PreviewDataStore.h"
#include "MagicStar/PacketAdapters/Preview/PreviewInventoryInput.h"
#include "MagicStar/PacketAdapters/Preview/PreviewInventoryPublication.h"
#include "MagicStar/PacketAdapters/Preview/PreviewStartup.h"
#include "MagicStar/PacketAdapters/Preview/PreviewTransferAudio.h"

#include <variant>

namespace magicstar::packet_adapters::preview_backend {
namespace {

using preview_wire::BodyCheck;
using preview_wire::BodyDisposition;
using preview_wire::WireModel;

constexpr auto ClientToServer = PacketDirection::ClientToServer;
constexpr auto ServerToClient = PacketDirection::ServerToClient;

struct PacketPolicy {
    PacketRoute route;
    std::optional<PacketDirection> direction;
};

[[nodiscard]] PacketPolicy SelectPacket(PacketId packet, WireModel source) noexcept {
    using Route = PacketRoute;
    const auto previewOnly = source == WireModel::P2259 ? Route::SourceOnlyPacket : Route::TargetOnlyPacket;
    switch (packet) {
    case 5:
    case 9:
    case 30:
    case 36:
    case 152:
        return {Route::ModeledBody, std::nullopt};
    case 77:
    case 78:
    case 90:
    case 144:
    case 147:
    case 315:
    case 332:
        return {Route::ModeledBody, ClientToServer};
    case 7:
    case 11:
    case 12:
    case 13:
    case 49:
    case 50:
    case 79:
    case 148:
    case 160:
    case 317:
    case 330:
    case 345:
    case 357: // The reviewed block-passenger model covers native publication.
    case 359:
        return {Route::ModeledBody, ServerToClient};
    case 143:
        return {Route::NativeNegotiation, ServerToClient};
    case 193:
        return {Route::NativeNegotiation, ClientToServer};
    case 166:
    case 167:
        return {source == WireModel::P2225 ? Route::SourceOnlyPacket : Route::TargetOnlyPacket, ServerToClient};
    case 361:
    case 367:
        // 367 has direction-specific variants. No projection is available for either.
        return {previewOnly, std::nullopt};
    case 362:
    case 364:
        return {previewOnly, ClientToServer};
    case 363:
    case 365:
    case 366:
        return {previewOnly, ServerToClient};
    default:
        return {Route::OutsideModeledDelta, std::nullopt};
    }
}

[[nodiscard]] BodyCheck StartupCheck(preview_startup::ProjectionStatus status) {
    using Status = preview_startup::ProjectionStatus;
    switch (status) {
    case Status::Converted: return {};
    case Status::InvalidBody: return {BodyDisposition::InvalidBody, "invalid startup packet body"};
    case Status::CannotRepresent: return {BodyDisposition::CannotRepresent, "startup fields need native semantics"};
    case Status::CapacityExceeded: return {BodyDisposition::CapacityExceeded, "startup body exceeds its budget"};
    }
    return {BodyDisposition::InvalidBody, "invalid startup projection status"};
}

[[nodiscard]] BodyCheck CheckNativeNegotiation(PacketId packet, std::string_view body, WireModel source) {
    if (packet == 193) {
        return preview_startup::ValidateRequestNetworkSettings(body, source)
            ? BodyCheck{} : BodyCheck{BodyDisposition::InvalidBody, "wrong protocol or incomplete settings request"};
    }
    std::string checkedSource;
    return StartupCheck(preview_startup::ProjectNetworkSettings(body, source, source, checkedSource));
}

[[nodiscard]] BodyCheck ProjectPlayerInput(
    std::string_view body, WireModel source, WireModel target, std::string& output) {
    if (body.size() > kPlayerAuthInputFrameBudget)
        return {BodyDisposition::CapacityExceeded, "PlayerAuthInput body exceeds its budget"};

    detail::PlayerAuthInputCursor cursor(body);
    const auto prefix = detail::readPlayerAuthInputPrefix(cursor);
    if (!prefix) return {BodyDisposition::InvalidBody, "invalid shared movement prefix"};
    if (prefix->flags[preview_ingress::implementation::kItemInteraction] ||
        prefix->flags[preview_ingress::implementation::kItemStackRequest]) {
        preview_ingress::InventoryInputLayout layout;
        return preview_ingress::ProjectInventoryInput(
            body, preview_ingress::InventoryPacket::PlayerAuthInput, source, target, output, layout);
    }
    P2225OrdinaryPlayerAuthInputLayout layout;
    return preview_ingress::ProjectOrdinaryMovement(body, source, target, output, layout);
}

[[nodiscard]] BodyCheck ProjectSharedBody(
    PacketId packet, std::string_view body, WireModel source, WireModel target, std::string& output) {
    switch (packet) {
    case 5: {
        P2225DisconnectBody layout;
        return preview_control::ProjectDisconnect(body, source, target, output, layout);
    }
    case 7:
        return StartupCheck(preview_startup::ProjectResourcePackStack(body, source, target, output));
    case 9: {
        preview_presentation::TextSummary layout;
        return preview_presentation::ProjectText(body, source, target, output, layout);
    }
    case 11:
        return StartupCheck(preview_startup::ProjectStartGame(body, source, target, output));
    case 12:
    case 13:
    case 357: {
        preview_passenger::PassengerLayout layout;
        return preview_passenger::ProjectBlockPassenger(
            body, static_cast<preview_passenger::PassengerPacket>(packet), source, target, output, layout);
    }
    case 30:
    case 147: {
        const auto type = packet == 30
            ? preview_ingress::InventoryPacket::Transaction : preview_ingress::InventoryPacket::StackRequest;
        preview_ingress::InventoryInputLayout layout;
        return preview_ingress::ProjectInventoryInput(body, type, source, target, output, layout);
    }
    case 36: {
        P2225PlayerActionBody layout;
        return preview_control::ProjectPlayerAction(body, source, target, output, layout);
    }
    case 49:
    case 50:
    case 148:
    case 317: {
        preview_inventory::PublicationSummary layout;
        return preview_inventory::ProjectPublication(
            body, static_cast<preview_inventory::PublicationPacket>(packet), source, target, output, layout);
    }
    case 77: {
        preview_command::VersionPolicy layout;
        return preview_command::ProjectRequest(body, output, layout);
    }
    case 78:
    case 90: {
        const auto type = packet == 78
            ? preview_command::EditorPacket::CommandBlockUpdate : preview_command::EditorPacket::StructureBlockUpdate;
        preview_command::EditorLayout layout;
        return preview_command::ProjectEditor(body, type, source, target, output, layout);
    }
    case 79: {
        preview_command::OutputLayout layout;
        return preview_command::ProjectOutput(body, source, target, output, layout);
    }
    case 144:
        return ProjectPlayerInput(body, source, target, output);
    case 152: {
        P2225EmoteList layout;
        return preview_collections::ProjectEmotes(body, source, target, output, layout);
    }
    case 160: {
        std::uint32_t count;
        return preview_collections::ProjectFog(body, source, target, output, count);
    }
    case 315: {
        P2225DiagnosticsCounts layout;
        return preview_collections::ProjectDiagnostics(body, source, target, output, layout);
    }
    case 330: {
        preview_data_store::BatchLayout layout;
        return preview_data_store::ProjectBatch(body, source, output, layout);
    }
    case 332:
        return preview_data_store::CheckUpdateProjection(body, source);
    case 345: {
        preview_presentation::AttributeLayerSummary layout;
        return preview_presentation::ProjectAttributeLayer(body, source, target, output, layout);
    }
    case 359: {
        preview_audio::SignedAudioLayout layout;
        return preview_audio::ProjectSignedAudio(body, source, target, output, layout);
    }
    default:
        return {BodyDisposition::CannotRepresent, "packet has no modeled body projection"};
    }
}

template <typename Format>
struct FormatPair {
    Format source;
    Format target;
};

using TransferFormats = FormatPair<preview_audio::TransferFormat>;
using SoundFormats = FormatPair<preview_audio::SoundFormat>;

struct PacketSelection {
    PacketRoute route;
    std::variant<std::monostate, TransferFormats, SoundFormats> formats{};
};

template <typename Format>
[[nodiscard]] PacketSelection SelectServerFormats(
    AdapterKey const& key, std::optional<Format> (*formatFor)(ProtocolId) noexcept) noexcept {
    const auto source = formatFor(key.protocols.source);
    const auto target = formatFor(key.protocols.target);
    // This rehearsal only covers crossing the two reviewed layouts of each packet.
    if (!source || !target || source == target) return {PacketRoute::UnsupportedProtocolPair};
    if (key.direction != ServerToClient) return {PacketRoute::UnsupportedDirection};
    return {PacketRoute::ModeledBody, FormatPair<Format>{*source, *target}};
}

[[nodiscard]] PacketSelection SelectProjection(AdapterKey const& key) noexcept {
    if (key.sourcePacketId == 85) return SelectServerFormats(key, preview_audio::TransferFormatFor);
    if (key.sourcePacketId == 86) return SelectServerFormats(key, preview_audio::SoundFormatFor);

    constexpr auto fixed = static_cast<ProtocolId>(WireModel::P2225);
    constexpr auto preview = static_cast<ProtocolId>(WireModel::P2259);
    if (key.protocols != ProtocolPair{fixed, preview} && key.protocols != ProtocolPair{preview, fixed})
        return {PacketRoute::UnsupportedProtocolPair};
    if (!AdapterRegistry::isValidDirection(key.direction))
        return {PacketRoute::UnsupportedDirection};

    const auto source = static_cast<WireModel>(key.protocols.source);
    const auto policy = SelectPacket(key.sourcePacketId, source);
    if (policy.direction && key.direction != *policy.direction)
        return {PacketRoute::UnsupportedDirection};
    return {policy.route};
}

} // namespace

PacketRoute ClassifyPacket(AdapterKey const& key) noexcept {
    return SelectProjection(key).route;
}

PacketProjection ProjectPacket(AdapterKey const& key, std::string_view sourceBody, std::string& output) {
    const auto [route, formats] = SelectProjection(key);
    if (const auto* transfer = std::get_if<TransferFormats>(&formats)) {
        preview_audio::TransferLayout layout;
        return {route, preview_audio::ProjectTransfer(sourceBody, transfer->source, transfer->target, output, layout)};
    }
    if (const auto* sound = std::get_if<SoundFormats>(&formats)) {
        preview_audio::SoundLayout layout;
        return {route, preview_audio::ProjectSound(sourceBody, sound->source, sound->target, output, layout)};
    }
    if (route == PacketRoute::NativeNegotiation) {
        const auto source = static_cast<WireModel>(key.protocols.source);
        return {route, CheckNativeNegotiation(key.sourcePacketId, sourceBody, source)};
    }
    if (route == PacketRoute::ModeledBody) {
        const auto source = static_cast<WireModel>(key.protocols.source);
        const auto target = static_cast<WireModel>(key.protocols.target);
        return {route, ProjectSharedBody(key.sourcePacketId, sourceBody, source, target, output)};
    }
    return {route, std::nullopt};
}

} // namespace magicstar::packet_adapters::preview_backend
