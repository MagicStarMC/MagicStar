#include "MagicStar/MagicStar.h"

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#include "MagicStar/Native/LegacyPacketObservation.h"
#include "MagicStar/Native/LoadedBlockAccess.h"
#include "MagicStar/Native/P944ItemAccess.h"
#include "MagicStar/PacketAdapters/Common/LegacyPlayControls.h"
#include "MagicStar/PacketAdapters/P1001/P1001AnvilDamage.h"
#include "MagicStar/PacketAdapters/P1001/P1001Ingress.h"
#include "MagicStar/PacketAdapters/P121/P121Gameplay.h"
#include "MagicStar/PacketAdapters/P2168/P2168PlayerChat.h"
#include "MagicStar/PacketAdapters/P924/P924Gameplay.h"
#include "MagicStar/PacketAdapters/P975/P975Actor.h"
#include "MagicStar/PacketAdapters/P975/P975BlockActor.h"
#include "MagicStar/PacketAdapters/P975/P975NativeBootstrap.h"
#include "MagicStar/PacketAdapters/P975/P975PacketRoutes.h"
#include "MagicStar/PacketAdapters/P944/P944Input.h"
#include "MagicStar/PacketAdapters/P944/P944InventoryWindow.h"
#include "MagicStar/PacketAdapters/P944/P944Prediction.h"
#include "MagicStar/PacketAdapters/P944/P944Gameplay.h"
#include "MagicStar/PacketAdapters/P975/P975PlayerPresentation.h"
#include "MagicStar/PacketAdapters/P975/P975ResourcePacks.h"
#include "MagicStar/PacketAdapters/P975/P975Sound.h"
#include "MagicStar/PacketAdapters/P944/P944ChunkDelivery.h"
#include "MagicStar/PacketAdapters/P975/P975ChunkDelivery.h"
#include "MagicStar/PacketAdapters/P2225/P2225Animate.h"
#include "MagicStar/PacketAdapters/P2225/P2225Disconnect.h"
#include "MagicStar/PacketAdapters/P2225/P2225PlayerMovement.h"
#include "ll/api/service/Bedrock.h"
#include "mc/legacy/ActorRuntimeID.h"
#include "mc/world/actor/player/Player.h"
#include "mc/world/level/Level.h"
#include <chrono>
#include <cmath>

namespace magicstar {

NetworkPeer::DataStatus MagicStar::PrepareP944Ingress(
    P2168IngressSelection const& snapshot, std::string& frame) {
    using namespace packet_adapters;
    using Status = NetworkPeer::DataStatus;
    const auto& selected = snapshot.connection;
    const auto target = selected.protocol == 944 ? Legacy924Or944::P944 : Legacy924Or944::P924;
    const bool is924 = target == Legacy924Or944::P924;
    const bool p121 = P121ReadinessBit(selected.protocol) != 0;
    const bool before898 = p121 && selected.protocol < 898;
    const auto project = SelectLegacyBlockProjector(selected.protocol);
    const auto reject = [&] {
        RejectLatestIngressSelection(selected);
        return Status::BrokenData;
    };
    std::size_t offset = 0;
    const auto header = wire::readVarUInt<std::uint32_t>(frame, offset);
    if (!header || *header > 0x3fffU) return reject();
    const auto id = *header & 0x3ffU;
    if (selected.protocol == 685) {
        static native::LegacyPacketObservation incoming;
        incoming.note(getSelf(), selected.protocol, id, "received");
        if (id == 5) {
            detail::PacketCursor reason(std::string_view(frame).substr(offset));
            getSelf().getLogger().info("MagicStar client_disconnect reason={}", reason.signed32());
        }
    }
    if (id == 1 || id == 193) return reject();
    const auto discard = [&] {
        static native::LegacyPacketObservation observation;
        observation.note(getSelf(), selected.protocol, id, "request_discarded");
        return Status::NoData;
    };
    const auto route = p121 ? ClassifyP121ClientPacket(selected.protocol, id)
                            : ClassifyP975ClientPacket(selected.protocol, *header);
    if (*header != id || route == P975ClientRoute::Discard || (is924 && IsP944OnlyPacket(id))) return discard();

    const auto runtime = snapshot.player_runtime_id.value_or(0);
    const auto current = [&]() -> IngressRecord* {
        auto* record = FindLegacyWorldRecord(selected.connection_identity, selected);
        if (!record) return nullptr;
        const auto& identity = record->identity;
        if (route == P975ClientRoute::Bootstrap || route == P975ClientRoute::AnnouncedPlayer) {
            if (route == P975ClientRoute::AnnouncedPlayer &&
                (!runtime || !record->startGameForwarded || record->startGameRuntimeId != runtime)) return nullptr;
            return mSessions.acceptsConnectionControl(identity.ownerKey, identity.connectionToken, selected.protocol) ? record : nullptr;
        }
        if (record->p944_inventory.binding() != selected.p944_item_binding ||
            (selected.p944_item_binding && selected.p944_item_binding->protocol() != selected.protocol)) return nullptr;
        if (route == P975ClientRoute::SpawnedWorld && !record->spawnForwarded) return nullptr;
        return runtime != 0 && record->startGameForwarded && record->startGameRuntimeId == runtime &&
            snapshot.authenticated_player && snapshot.authenticated_player->runtime_id == runtime &&
            record->authenticated_player == snapshot.authenticated_player &&
            mSessions.isAuthenticated(identity.ownerKey, identity.connectionToken, selected.protocol) ? record : nullptr;
    };
    const bool needsUniqueId = id == 74 || id == 155 || id == 171;
    std::optional<std::int64_t> playerUniqueId;
    std::shared_ptr<const P944InventoryWindow> closingWindow;
    {
        std::scoped_lock lock(mIngressMutex);
        const auto* record = current();
        if (!record) return Status::NoData;
        if (needsUniqueId) playerUniqueId = record->startGamePlayerUniqueId;
        if (id == 47) closingWindow = record->p944_window;
    }

    const auto body = std::string_view(frame).substr(offset);
    const auto& binding = selected.p944_item_binding;
    const auto itemAccess = native::MakeP944ItemResolvers(binding);
    const P975StackRequestItemResolver stackItem = [&](std::int16_t item, std::uint32_t metadata) {
        return binding ? native::ResolveP944Item(*binding, item, metadata) : std::nullopt;
    };
    const P975TransactionResolvers transaction{itemAccess, [&](const std::array<std::int32_t, 3>& position)
        -> std::optional<std::uint32_t> {
        if (std::this_thread::get_id() != snapshot.simulation_thread) return std::nullopt;
        {
            std::scoped_lock lock(mIngressMutex);
            if (mLatestLevelThread != snapshot.simulation_thread || !current()) return std::nullopt;
        }
        const auto loaded = native::ReadLoadedPlayerBlockNetworkId(runtime, position);
        // All 16 bed states in the pinned 2225 registry. Sample before BDS handles
        // the transaction, without changing reach or trusting a client position.
        static constexpr std::array<std::uint32_t, 16> beds{
            313457523U, 2157998722U, 2336821973U, 3052493060U, 3553118248U, 3213305293U,
            1281515402U, 4107799631U, 2268230312U, 1926056213U, 1058184002U, 2005954767U,
            3323536883U, 870749642U, 2113490573U, 950648196U};
        if (selected.protocol == 685 && loaded && std::ranges::find(beds, *loaded) != beds.end()) {
            using Clock = std::chrono::steady_clock;
            static thread_local Clock::time_point next;
            const auto now = Clock::now();
            if (now >= next) {
                next = now + std::chrono::seconds(1);
                if (auto level = ll::service::getLevel()) {
                    if (auto player = level->getRuntimePlayer(ActorRuntimeID{runtime})) {
                        const auto pos = player->getPosition();
                        const auto dx = pos.x - (position[0] + 0.5);
                        const auto dz = pos.z - (position[2] + 0.5);
                        getSelf().getLogger().info(
                            "MagicStar bed_use protocol=685 packet={} state={} horizontal={:.2f} dy={:.2f}",
                            id, *loaded, std::hypot(dx, dz), pos.y - position[1]);
                    }
                }
            }
        }
        return loaded;
    }};
    std::string converted;
    bool accepted = false;
    bool bodyOnly = false;
    bool preserve = false;
    switch (id) {
    case 5:
        bodyOnly = true;
        accepted = ConvertLegacyDisconnectToP2225(selected.protocol, body, converted);
        break;
    case 8:
        accepted = ConvertP975ResourcePackResponseFrameToP2225(frame, converted) == ResourcePackConversionStatus::Converted;
        break;
    case 84:
        accepted = ConvertP975ResourcePackChunkRequestFrameToP2225(frame, converted) == ResourcePackConversionStatus::Converted;
        break;
    case 129: case 135:
        accepted = ConvertP975ChunkControlToP2225(frame, converted) == P2225ChunkConversionStatus::Converted;
        break;
    case 175:
        accepted = ConvertP944SubChunkRequestToP2225(frame, converted) == P2225ChunkConversionStatus::Converted;
        break;
    case 27:
        bodyOnly = true;
        accepted = ConvertEarlyActorJumpRequest(body, converted, runtime);
        break;
    case 30: {
        static native::LegacyPacketObservation transactionRejection;
        if (!binding) {
            transactionRejection.note(getSelf(), selected.protocol, id, "transaction_binding_missing");
            break;
        }
        bodyOnly = true;
        const auto status = p121 ? ConvertP121TransactionBodyToP2225(selected.protocol, body, converted, transaction, project)
            : is924 ? ConvertP944TransactionBodyToP2225<Legacy924Or944::P924>(body, converted, transaction, project)
                    : ConvertP944TransactionBodyToP2225(body, converted, transaction);
        accepted = status == P975InventoryStatus::Converted;
        if (!accepted) {
            transactionRejection.note(getSelf(), selected.protocol, id,
                status == P975InventoryStatus::Malformed ? "transaction_malformed" :
                status == P975InventoryStatus::TooLarge ? "transaction_too_large" : "transaction_unsupported");
        }
        break;
    }
    case 31:
        bodyOnly = true;
        accepted = binding && P1001InputNamesPlayer(id, body, runtime) &&
            ConvertP944EquipmentBodyToP2225(body, converted, itemAccess, project) == P975InventoryStatus::Converted;
        break;
    case 34: case 35: case 68: case 97: case 125: case 184: case 185:
        bodyOnly = true;
        accepted = ConvertLegacyPlayerRequest(selected.protocol, id, body, converted) &&
            ValidateP1001GameplayRequest(id, frame, converted, runtime);
        break;
    case 74:
        bodyOnly = true;
        accepted = ConvertLegacyBossRequestToP2225(body, playerUniqueId, converted);
        break;
    case 60: case 62: case 64: case 75: case 98: case 105: case 109:
    case 139: case 177: case 178:
    case 131: case 154: case 306:
        preserve = true;
        accepted = ValidateP1001GameplayRequest(id, frame, body, runtime);
        break;
    case 78: case 90: case 132:
        bodyOnly = selected.protocol == 685 || id == 90;
        preserve = !bodyOnly;
        accepted = selected.protocol == 685 ? ConvertP685EditorRequest(id, body, converted)
            : id == 90 ? ConvertP1001RequestBody(id, body, converted)
                       : ValidateP1001GameplayRequest(id, frame, body, runtime);
        break;
    case 24: case 120:
        accepted = ConvertP685SoundRequest(id, body, converted);
        break;
    case 156: {
        // No dedicated-server handler. Keep the reported ID, never log client text.
        const auto reported = ReadP685Violation(body);
        if (!reported) return discard();
        static native::LegacyPacketObservation warnings;
        warnings.note(getSelf(), selected.protocol, *reported, "client_reported_violation");
        return Status::NoData;
    }
    case 92: case 155: case 171: case 194: {
        preserve = true;
        if (needsUniqueId && !P685RequestNamesPlayer(id, body, playerUniqueId)) break;
        accepted = ValidateP1001GameplayRequest(id, frame, body, runtime);
        break;
    }
    case 141:
        bodyOnly = is924;
        accepted = is924 ? ConvertP924AnvilDamageToP2225(body, converted)
                         : convertP1001AnvilDamageFrameToP2225(frame, converted) == AnvilDamageConversionStatus::Converted;
        break;
    case 36:
        bodyOnly = is924;
        preserve = !is924;
        accepted = is924 ? ConvertP924PlayerActionToP2225(selected.protocol, body, converted, runtime)
                         : ValidateP975PlayerRequest(id, body, runtime);
        break;
    case 19:
        accepted = P1001InputNamesPlayer(id, body, runtime) &&
            convertP1001MovePlayerFrameToP2225(frame, converted) == PlayerMovementConversionStatus::Converted;
        break;
    case 44:
        bodyOnly = before898;
        accepted = before898 ? ConvertP121AnimateToP2225(selected.protocol, body, converted, runtime) :
            P1001InputNamesPlayer(id, body, runtime) &&
            ConvertP975AnimateFrameToP2225(frame, converted) == AnimateConversionStatus::Converted;
        break;
    case 9:
        bodyOnly = p121;
        preserve = !p121;
        accepted = p121 ? ConvertP121TextToP2225(selected.protocol, body, converted) :
            ValidateP2168PlayerChat(body);
        break;
    case 33:
        if (before898) {
            bodyOnly = true;
            accepted = ConvertP121InteractToP2225(body, converted, runtime);
        } else {
            preserve = true;
            accepted = ValidatePlayerInteract(body, runtime);
        }
        break;
    case 77:
        bodyOnly = before898;
        preserve = !before898;
        accepted = before898 ? ConvertP121CommandRequestToP2225(body, converted) :
            ValidateP975PlayerRequest(id, body, runtime);
        break;
    case 56:
        bodyOnly = true;
        accepted = is924 ? ConvertP924BlockActorToP2225(body, converted)
                         : ConvertP975BlockActorDataToP2225(body, converted) == P975BlockActorStatus::kConverted;
        break;
    case 93:
        bodyOnly = true;
        accepted = body.size() >= 16 && detail::p2225RosterPackUuid(body.substr(0, 16)) == snapshot.authenticated_player->uuid &&
            ConvertP975PlayerSkinToP2225(body, converted) == P975PresentationStatus::kConverted;
        break;
    case 147:
        bodyOnly = p121;
        accepted = binding && (p121 ? ConvertP121ItemStackRequestBodyToP2225(selected.protocol, body, converted, stackItem, project)
            : convertP1001ItemStackRequestFrameToP2225(frame, converted, nullptr, stackItem, project, is924 ? 63 : 66)) ==
            ItemStackRequestConversionStatus::Converted;
        break;
    case 123:
        accepted = ConvertLegacyLevelSoundToP2225(selected.protocol, frame, converted) == SoundConversionStatus::Converted;
        break;
    case 144:
        accepted = binding && (p121 ? ConvertP121PlayerAuthInputFrameToP2225(selected.protocol, frame, converted,
            {transaction, stackItem}, project) : is924 ? ConvertP944PlayerAuthInputFrameToP2225<Legacy924Or944::P924>(
            frame, converted, {transaction, stackItem}, project) : ConvertP944PlayerAuthInputFrameToP2225(
            frame, converted, {transaction, stackItem})) == PlayerAuthInputConversionStatus::Converted;
        break;
    case 323: case 340:
        preserve = true;
        accepted = ValidateP1001BootstrapRequest(id, frame, body);
        break;
    case 45: case 113: case 312:
        preserve = true;
        accepted = ValidateAnnouncedPlayerRequest(id, body, runtime);
        break;
    case 138:
        bodyOnly = p121 && selected.protocol <= 712;
        preserve = !bodyOnly;
        accepted = bodyOnly ? ConvertP712EmoteToP2225(body, runtime, converted)
                            : ValidateP975PlayerRequest(id, body, runtime);
        break;
    case 332:
        preserve = true;
        accepted = ValidateLegacyDataStoreUpdate(selected.protocol, body);
        break;
    case 343:
        bodyOnly = true;
        accepted = ConvertP1001RequestBody(id, body, converted);
        break;
    case 322:
        bodyOnly = true;
        accepted = ConvertLegacyPredictionToP2225(selected.protocol, body, converted);
#if MAGICSTAR_MANAGED_RAKNET_LAB
        if (accepted) {
            static native::LegacyPacketObservation prediction;
            prediction.note(getSelf(), selected.protocol, id, "prediction_converted");
        }
#endif
        break;
    case 307:
        preserve = true;
        accepted = ValidateP2168InventoryOptions(body);
        if (accepted && InventoryObservationEnabled()) {
            static native::LegacyPacketObservation layout;
            layout.note(getSelf(), selected.protocol, id, "request_validated");
        }
        break;
    default: {
        preserve = true;
        BootstrapControlFrame control;
        accepted = InspectP975BootstrapControlFrame(frame, control) == BootstrapControlStatus::kValidated ||
            ValidateP975PlayerRequest(id, body, runtime);
        break;
    }
    }
    if (!accepted) return id == 4 || id == 8 ? reject() : discard();
    if (bodyOnly) converted.insert(0, frame, 0, offset);
    std::scoped_lock lock(mIngressMutex);
    auto* record = current();
    if (!record || (needsUniqueId && record->startGamePlayerUniqueId != playerUniqueId))
        return Status::NoData;
    if (id == 47) {
        if (closingWindow != record->p944_window) return Status::NoData;
        if (closingWindow && !body.empty() && static_cast<std::uint8_t>(body.front()) == closingWindow->id())
            record->p944_window.reset();
    }
    if (NeedsLegacyInitialLoadingEnd(selected.protocol)) {
        if (id == 113) {
            if (record->spawnForwarded) record->initialLoading.confirmSpawnInitialization();
            else record->initialLoading.confirmInitialization();
        }
        if (id == 45) record->initialLoading.confirmRespawn();
    }
    if (!preserve) frame.swap(converted);
    return Status::HasData;
}

} // namespace magicstar
#endif
