#include "MagicStar/MagicStar.h"

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#include "MagicStar/Native/LegacyPacketObservation.h"
#include "MagicStar/Native/LoadedBlockAccess.h"
#include "MagicStar/Native/P975ItemAccess.h"
#include "MagicStar/PacketAdapters/Common/LegacyPlayControls.h"
#include "MagicStar/PacketAdapters/P1001/P1001AnvilDamage.h"
#include "MagicStar/PacketAdapters/P1001/P1001Ingress.h"
#include "MagicStar/PacketAdapters/P2168/P2168PlayerChat.h"
#include "MagicStar/PacketAdapters/P975/P975Actor.h"
#include "MagicStar/PacketAdapters/P975/P975BlockActor.h"
#include "MagicStar/PacketAdapters/P975/P975NativeBootstrap.h"
#include "MagicStar/PacketAdapters/P975/P975PacketRoutes.h"
#include "MagicStar/PacketAdapters/P975/P975PlayerAuthInput.h"
#include "MagicStar/PacketAdapters/P975/P975PlayerPresentation.h"
#include "MagicStar/PacketAdapters/P975/P975ResourcePacks.h"
#include "MagicStar/PacketAdapters/P975/P975Sound.h"
#include "MagicStar/PacketAdapters/P975/P975World.h"
#include "MagicStar/PacketAdapters/P2225/P2225Animate.h"
#include "MagicStar/PacketAdapters/P2225/P2225Disconnect.h"
#include "MagicStar/PacketAdapters/P2225/P2225MovementRequests.h"

namespace magicstar {

NetworkPeer::DataStatus MagicStar::PrepareP975Ingress(
    P2168IngressSelection const& snapshot, std::string& frame) {
    using namespace packet_adapters;
    using Status = NetworkPeer::DataStatus;
    const auto& selected = snapshot.connection;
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
        observation.note(getSelf(), 975, id, "request_discarded");
        return Status::NoData;
    };
    const auto route = ClassifyP975ClientPacket(selected.protocol, *header);
    if (*header != id || route == P975ClientRoute::Discard) return discard();

    const auto runtime = snapshot.player_runtime_id.value_or(0);
    const auto current = [&]() -> const IngressRecord* {
        const auto* record = FindLegacyWorldRecord(selected.connection_identity, selected);
        if (!record) return nullptr;
        const auto& identity = record->identity;
        if (route == P975ClientRoute::Bootstrap || route == P975ClientRoute::AnnouncedPlayer) {
            if (route == P975ClientRoute::AnnouncedPlayer &&
                (!runtime || !record->startGameForwarded || record->startGameRuntimeId != runtime)) return nullptr;
            return mSessions.acceptsConnectionControl(identity.ownerKey, identity.connectionToken, 975) ? record : nullptr;
        }
        if (record->p975_inventory.binding() != selected.p975_item_binding) return nullptr;
        if (route == P975ClientRoute::SpawnedWorld && !record->spawnForwarded) return nullptr;
        return runtime != 0 && record->startGameForwarded && record->startGameRuntimeId == runtime &&
            snapshot.authenticated_player && snapshot.authenticated_player->runtime_id == runtime &&
            record->authenticated_player == snapshot.authenticated_player &&
            mSessions.isAuthenticated(identity.ownerKey, identity.connectionToken, 975) ? record : nullptr;
    };
    std::optional<std::int64_t> bossPlayer;
    {
        std::scoped_lock lock(mIngressMutex);
        const auto* record = current();
        if (!record) return Status::NoData;
        if (id == 74) bossPlayer = record->startGamePlayerUniqueId;
    }

    const auto body = std::string_view(frame).substr(offset);
    const auto& binding = selected.p975_item_binding;
    const auto itemAccess = native::MakeP975ItemResolvers(binding);
    const P975StackRequestItemResolver stackItem = [&](std::int16_t item, std::uint32_t metadata) {
        return binding ? native::ResolveP975Item(*binding, item, metadata) : std::nullopt;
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
    case 5:
        bodyOnly = true;
        accepted = ConvertLegacyDisconnectToP2225(975, body, converted);
        break;
    case 74:
        bodyOnly = true;
        accepted = ConvertLegacyBossRequestToP2225(body, bossPlayer, converted);
        break;
    case 60: case 62: case 64: case 75: case 98: case 105: case 109:
    case 139: case 177: case 178:
    case 34: case 35: case 68: case 97: case 125: case 184: case 185:
    case 78: case 131: case 132: case 154: case 306:
        preserve = true;
        accepted = ValidateP1001GameplayRequest(id, frame, body, runtime);
        break;
    case 90:
        bodyOnly = true;
        accepted = ConvertP1001RequestBody(id, body, converted);
        break;
    case 141:
        accepted = convertP1001AnvilDamageFrameToP2225(frame, converted) == AnvilDamageConversionStatus::Converted;
        break;
    case 8:
        accepted = ConvertP975ResourcePackResponseFrameToP2225(frame, converted) == ResourcePackConversionStatus::Converted;
        break;
    case 84:
        accepted = ConvertP975ResourcePackChunkRequestFrameToP2225(frame, converted) == ResourcePackConversionStatus::Converted;
        break;
    case 129: case 135: case 175:
        accepted = ConvertP975ChunkControlToP2225(frame, converted) == P2225ChunkConversionStatus::Converted;
        break;
    case 27:
        preserve = true;
        accepted = ValidateLegacyOptionalRequest(id, body, runtime);
        break;
    case 30: {
        static native::LegacyPacketObservation transactionRejection;
        if (!binding) {
            transactionRejection.note(getSelf(), 975, id, "transaction_binding_missing");
            break;
        }
        const auto status = ConvertP975InventoryTransactionFrameToP2225(frame, converted, transaction);
        accepted = status == P975InventoryStatus::Converted;
        if (!accepted) {
            transactionRejection.note(getSelf(), 975, id,
                status == P975InventoryStatus::Malformed ? "transaction_malformed" :
                status == P975InventoryStatus::TooLarge ? "transaction_too_large" : "transaction_unsupported");
        }
        break;
    }
    case 31:
        accepted = binding && P1001InputNamesPlayer(id, body, runtime) &&
            ConvertP975MobEquipmentFrameToP2225(frame, converted, itemAccess) == P975InventoryStatus::Converted;
        break;
    case 19:
        accepted = P1001InputNamesPlayer(id, body, runtime) &&
            ConvertP975MovePlayerFrameToP2225(frame, converted) == PlayerMovementConversionStatus::Converted;
        break;
    case 44:
        accepted = P1001InputNamesPlayer(id, body, runtime) &&
            ConvertP975AnimateFrameToP2225(frame, converted) == AnimateConversionStatus::Converted;
        break;
    case 9:
        preserve = true;
        accepted = ValidateP2168PlayerChat(body);
        break;
    case 33:
        preserve = true;
        accepted = ValidatePlayerInteract(body, runtime);
        break;
    case 56:
        bodyOnly = true;
        accepted = ConvertP975BlockActorDataToP2225(body, converted) == P975BlockActorStatus::kConverted;
        break;
    case 93:
        bodyOnly = true;
        accepted = body.size() >= 16 && detail::p2225RosterPackUuid(body.substr(0, 16)) == snapshot.authenticated_player->uuid &&
            ConvertP975PlayerSkinToP2225(body, converted) == P975PresentationStatus::kConverted;
        break;
    case 147:
        accepted = binding && ConvertP975ItemStackRequestFrameToP2225(frame, converted, stackItem) == ItemStackRequestConversionStatus::Converted;
        break;
    case 123:
        accepted = ConvertP975LevelSoundEventFrameToP2225(frame, converted) == SoundConversionStatus::Converted;
        break;
    case 144:
        accepted = binding && ConvertP975PlayerAuthInputFrameToP2225(frame, converted, {transaction, stackItem}) == PlayerAuthInputConversionStatus::Converted;
        break;
    case 323: case 340:
        preserve = true;
        accepted = ValidateP1001BootstrapRequest(id, frame, body);
        break;
    case 45: case 113: case 312:
        preserve = true;
        accepted = ValidateAnnouncedPlayerRequest(id, body, runtime);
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
        preserve = true;
        accepted = ValidateP2225MovementPredictionSyncBody<130>(body);
        break;
    case 307:
        preserve = true;
        accepted = ValidateP2168InventoryOptions(body);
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
    const auto* record = current();
    if (!record || (id == 74 && record->startGamePlayerUniqueId != bossPlayer)) return Status::NoData;
    if (!preserve) frame.swap(converted);
    return Status::HasData;
}

} // namespace magicstar
#endif
