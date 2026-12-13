#include "MagicStar/MagicStar.h"

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#include "MagicStar/Native/LegacyPacketObservation.h"
#include "MagicStar/Native/LoadedBlockAccess.h"
#include "MagicStar/Native/P944ItemAccess.h"
#include "MagicStar/PacketAdapters/P1001/P1001Ingress.h"
#include "MagicStar/PacketAdapters/P121/P121Gameplay.h"
#include "MagicStar/PacketAdapters/P924/P924Gameplay.h"
#include "MagicStar/PacketAdapters/P975/P975Actor.h"
#include "MagicStar/PacketAdapters/P975/P975BlockActor.h"
#include "MagicStar/PacketAdapters/P975/P975NativeBootstrap.h"
#include "MagicStar/PacketAdapters/P975/P975PacketRoutes.h"
#include "MagicStar/PacketAdapters/P944/P944Input.h"
#include "MagicStar/PacketAdapters/P944/P944Gameplay.h"
#include "MagicStar/PacketAdapters/P975/P975PlayerPresentation.h"
#include "MagicStar/PacketAdapters/P975/P975ResourcePacks.h"
#include "MagicStar/PacketAdapters/P975/P975Sound.h"
#include "MagicStar/PacketAdapters/P944/P944ChunkDelivery.h"
#include "MagicStar/PacketAdapters/P975/P975ChunkDelivery.h"
#include "MagicStar/PacketAdapters/P2225/P2225Animate.h"
#include "MagicStar/PacketAdapters/P2225/P2225PlayerMovement.h"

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
    if (id == 1 || id == 193) return reject();
    const auto discard = [&] {
        static native::LegacyPacketObservation observation;
        observation.note(getSelf(), selected.protocol, id, "request_discarded");
        return Status::NoData;
    };
    const auto route = p121 ? ClassifyP121ClientPacket(selected.protocol, id) : ClassifyP975ClientPacket(id);
    if (*header != id || route == P975ClientRoute::Discard || (is924 && IsP944OnlyPacket(id))) return discard();

    const auto runtime = snapshot.player_runtime_id.value_or(0);
    const auto current = [&]() -> IngressRecord* {
        auto* record = FindLegacyWorldRecord(selected.connection_identity, selected);
        if (!record || record->p944_inventory.binding() != selected.p944_item_binding ||
            (selected.p944_item_binding && selected.p944_item_binding->protocol() != selected.protocol)) return nullptr;
        const auto& identity = record->identity;
        if (route == P975ClientRoute::Bootstrap) {
            const auto session = mSessions.lookup(identity.ownerKey);
            return session && session->protocol == selected.protocol && session->connectionToken == identity.connectionToken &&
                (session->state == SessionState::LoginForwarded || session->state == SessionState::Authenticated) ? record : nullptr;
        }
        return runtime != 0 && record->startGameForwarded && record->startGameRuntimeId == runtime &&
            snapshot.authenticated_player && snapshot.authenticated_player->runtime_id == runtime &&
            record->authenticated_player == snapshot.authenticated_player &&
            mSessions.isAuthenticated(identity.ownerKey, identity.connectionToken, selected.protocol) ? record : nullptr;
    };
    {
        std::scoped_lock lock(mIngressMutex);
        if (!current()) return Status::NoData;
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
        return native::ReadLoadedPlayerBlockNetworkId(runtime, position);
    }};
    std::string converted;
    bool accepted = false;
    bool bodyOnly = false;
    bool preserve = false;
    switch (id) {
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
    case 36:
        bodyOnly = is924;
        preserve = !is924;
        accepted = is924 ? ConvertP924PlayerActionToP2225(body, converted, runtime)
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
        bodyOnly = true;
        accepted = p121 ? ConvertP121TextToP2225(selected.protocol, body, converted) :
            ConvertP975TextToP2225(body, converted) == P975PresentationStatus::kConverted;
        break;
    case 33:
        if (before898) {
            bodyOnly = true;
            accepted = ConvertP121InteractToP2225(body, converted, runtime);
        } else {
            preserve = true;
            BootstrapControlFrame control;
            accepted = InspectP975BootstrapControlFrame(frame, control) == BootstrapControlStatus::kValidated;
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
        accepted = ValidateP1001AnnouncedRequest(id, frame, body, runtime);
        break;
    case 307:
        bodyOnly = p121 && selected.protocol <= 819;
        preserve = !bodyOnly;
        accepted = bodyOnly ? ConvertEarlyP121InventoryOptionsToP2225(body, converted)
                            : ValidateP2168InventoryOptions(body);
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
    if (!record) return Status::NoData;
    if (P121NeedsInitialLoadingEnd(selected.protocol)) {
        if (id == 113) record->p121_initial_loading.confirmInitialization();
        if (id == 45) record->p121_initial_loading.confirmRespawn();
    }
    if (!preserve) frame.swap(converted);
    return Status::HasData;
}

} // namespace magicstar
#endif
