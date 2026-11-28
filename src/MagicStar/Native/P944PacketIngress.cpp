#include "MagicStar/MagicStar.h"

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#include "MagicStar/Native/LegacyPacketObservation.h"
#include "MagicStar/Native/LoadedBlockAccess.h"
#include "MagicStar/Native/P944ItemAccess.h"
#include "MagicStar/PacketAdapters/P1001Ingress.h"
#include "MagicStar/PacketAdapters/P975Actor.h"
#include "MagicStar/PacketAdapters/P975BlockActor.h"
#include "MagicStar/PacketAdapters/P975NativeBootstrap.h"
#include "MagicStar/PacketAdapters/P975PacketRoutes.h"
#include "MagicStar/PacketAdapters/P944Input.h"
#include "MagicStar/PacketAdapters/P975PlayerPresentation.h"
#include "MagicStar/PacketAdapters/P975ResourcePacks.h"
#include "MagicStar/PacketAdapters/P975Sound.h"
#include "MagicStar/PacketAdapters/P944ChunkDelivery.h"
#include "MagicStar/PacketAdapters/P975ChunkDelivery.h"
#include "MagicStar/PacketAdapters/P2225Animate.h"
#include "MagicStar/PacketAdapters/P2225PlayerMovement.h"

namespace magicstar {

NetworkPeer::DataStatus MagicStar::PrepareP944Ingress(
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
        observation.note(getSelf(), 944, id, "request_discarded");
        return Status::NoData;
    };
    const auto route = ClassifyP975ClientPacket(id);
    if (*header != id || route == P975ClientRoute::Discard) return discard();

    const auto runtime = snapshot.player_runtime_id.value_or(0);
    const auto current = [&] {
        const auto* record = FindLegacyWorldRecord(selected.connection_identity, selected);
        if (!record || record->p944_inventory.binding() != selected.p944_item_binding) return false;
        const auto& identity = record->identity;
        if (route == P975ClientRoute::Bootstrap) {
            const auto session = mSessions.lookup(identity.ownerKey);
            return session && session->protocol == 944 && session->connectionToken == identity.connectionToken &&
                (session->state == SessionState::LoginForwarded || session->state == SessionState::Authenticated);
        }
        return runtime != 0 && record->startGameForwarded && record->startGameRuntimeId == runtime &&
            snapshot.authenticated_player && snapshot.authenticated_player->runtime_id == runtime &&
            record->authenticated_player == snapshot.authenticated_player &&
            mSessions.isAuthenticated(identity.ownerKey, identity.connectionToken, 944);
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
    case 30: {
        static native::LegacyPacketObservation transactionRejection;
        if (!binding) {
            transactionRejection.note(getSelf(), 944, id, "transaction_binding_missing");
            break;
        }
        bodyOnly = true;
        const auto status = ConvertP944TransactionBodyToP2225(body, converted, transaction);
        accepted = status == P975InventoryStatus::Converted;
        if (!accepted) {
            transactionRejection.note(getSelf(), 944, id,
                status == P975InventoryStatus::Malformed ? "transaction_malformed" :
                status == P975InventoryStatus::TooLarge ? "transaction_too_large" : "transaction_unsupported");
        }
        break;
    }
    case 31:
        bodyOnly = true;
        accepted = binding && P1001InputNamesPlayer(id, body, runtime) &&
            ConvertP944EquipmentBodyToP2225(body, converted, itemAccess) == P975InventoryStatus::Converted;
        break;
    case 19:
        accepted = P1001InputNamesPlayer(id, body, runtime) &&
            convertP1001MovePlayerFrameToP2225(frame, converted) == PlayerMovementConversionStatus::Converted;
        break;
    case 44:
        accepted = P1001InputNamesPlayer(id, body, runtime) &&
            ConvertP975AnimateFrameToP2225(frame, converted) == AnimateConversionStatus::Converted;
        break;
    case 9:
        bodyOnly = true;
        accepted = ConvertP975TextToP2225(body, converted) == P975PresentationStatus::kConverted;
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
        accepted = binding && convertP1001ItemStackRequestFrameToP2225(frame, converted, nullptr,
            stackItem, ProjectP2225BlockToP944) == ItemStackRequestConversionStatus::Converted;
        break;
    case 123:
        // Only 975 writes the absent FireAtPosition marker. Convert through
        // the common validator without ever guessing a block ID on ingress.
        if (body.size() < kP2225SoundBodyBudget) {
            auto withAbsentPosition = frame;
            withAbsentPosition.push_back('\0');
            std::size_t soundOffset = offset;
            const auto sound = wire::readVarUInt<std::uint32_t>(frame, soundOffset);
            accepted = sound && *sound < 599 && ConvertP975LevelSoundEventFrameToP2225(
                withAbsentPosition, converted) == SoundConversionStatus::Converted;
        }
        break;
    case 144:
        accepted = binding && ConvertP944PlayerAuthInputFrameToP2225(frame, converted, {transaction, stackItem}) == PlayerAuthInputConversionStatus::Converted;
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
    if (!current()) return Status::NoData;
    if (!preserve) frame.swap(converted);
    return Status::HasData;
}

} // namespace magicstar
#endif
