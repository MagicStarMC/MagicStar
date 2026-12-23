#include "MagicStar/Native/P2225CompatibilityChecks.h"

#if defined(MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD) && MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#include "MagicStar/Native/ItemRegistryAccess.h"
#include "MagicStar/Native/PacketBodyDigest.h"
#include "MagicStar/PacketAdapters/P1001/P1001AnvilDamage.h"
#include "MagicStar/PacketAdapters/P1001/P1001BodyPacket.h"
#include "MagicStar/PacketAdapters/P1001/P1001InventoryTransaction.h"
#include "MagicStar/PacketAdapters/P1001/P1001ItemStackRequest.h"
#include "MagicStar/PacketAdapters/Common/LegacyInitialLoading.h"
#include "MagicStar/PacketAdapters/P2225/P2225ActorData.h"
#include "MagicStar/PacketAdapters/P2225/P2225AddActor.h"
#include "MagicStar/PacketAdapters/P2225/P2225AddItemActor.h"
#include "MagicStar/PacketAdapters/P2225/P2225Animate.h"
#include "MagicStar/PacketAdapters/P2225/P2225BlockProjection.h"
#include "MagicStar/PacketAdapters/P2225/P2225BlockUpdates.h"
#include "MagicStar/PacketAdapters/P2225/P2225CameraPresets.h"
#include "MagicStar/PacketAdapters/P2225/P2225ChunkDelivery.h"
#include "MagicStar/PacketAdapters/P2225/P2225CraftingData.h"
#include "MagicStar/PacketAdapters/P2225/P2225CreativeContent.h"
#include "MagicStar/PacketAdapters/P2225/P2225InitialWorldToP2168.h"
#include "MagicStar/PacketAdapters/P2225/P2225Inventory.h"
#include "MagicStar/PacketAdapters/P2225/P2225PlayerAuthInput.h"
#include "MagicStar/PacketAdapters/P2225/P2225PlayerList.h"
#include "MagicStar/PacketAdapters/P2225/P2225PlayerMovement.h"
#include "MagicStar/PacketAdapters/P2225/P2225ResourcePacks.h"
#include "MagicStar/PacketAdapters/P2225/P2225Sound.h"
#include "MagicStar/PacketAdapters/P2225/P2225StartGameToP1001.h"
#include "MagicStar/PacketAdapters/P2225/P2225StartGameToP2168.h"
#include "MagicStar/PacketAdapters/Common/PacketWire.h"
#include "MagicStar/PacketAdapters/P2168/P2168ResourcePacks.h"
#include "MagicStar/PacketAdapters/P2168/P2168StartGame.h"
#include "MagicStar/PacketAdapters/P2193/P2193InitialWorld.h"
#if MAGICSTAR_MANAGED_RAKNET_LAB
#include "MagicStar/PacketAdapters/P2225/P2225CameraMotion.h"
#include "MagicStar/PacketAdapters/P944/P944Inventory.h"
#include "MagicStar/PacketAdapters/P944/P944Prediction.h"
#endif

#include "ll/api/mod/NativeMod.h"
#include "ll/api/service/Bedrock.h"

#include "mc/deps/core/utility/BinaryStream.h"
#include "mc/deps/core/utility/ReadOnlyBinaryStream.h"
#include "mc/deps/shared_types/v1_26_50/camera/CameraPreset.h"
#include "mc/network/MinecraftPacketIds.h"
#include "mc/network/MinecraftPackets.h"
#include "mc/network/packet/CameraPresetsPacket.h"
#include "mc/network/packet/ClientCacheStatusPacket.h"
#if MAGICSTAR_MANAGED_RAKNET_LAB
#include "mc/network/packet/ClientMovementPredictionSyncPacket.h"
#endif
#include "mc/network/packet/InventoryContentPacket.h"
#include "mc/network/packet/InventorySlotPacket.h"
#include "mc/network/packet/InventoryTransactionPacket.h"
#include "mc/network/packet/MovePlayerPacket.h"
#include "mc/network/packet/PlayerAuthInputPacket.h"
#include "mc/network/packet/PlayerListPacket.h"
#include "mc/network/packet/ResourcePackClientResponsePacket.h"
#include "mc/network/packet/StartGamePacket.h"
#include "mc/network/packet/SubChunkPacket.h"
#include "mc/network/packet/SubChunkRequestPacket.h"
#include "mc/network/packet/UpdateBlockPacket.h"
#include "mc/network/packet/UpdateBlockSyncedPacket.h"
#include "mc/network/packet/UpdateSubChunkBlocksPacket.h"
#include "mc/network/packet/UpdateSubChunkNetworkBlockInfo.h"
#include "mc/world/actor/player/PlayerListEntry.h"
#include "mc/world/inventory/transaction/InventoryAction.h"
#include "mc/world/inventory/transaction/InventoryTransactionItemGroup.h"
#include "mc/world/item/ItemStack.h"
#include "mc/world/level/Level.h"
#include "mc/world/level/block/definition/ServerBlockProperty.h"
#include "mc/world/level/storage/LevelData.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace magicstar::native {

bool validateP2225ToP2168Bootstrap(ll::mod::NativeMod& mod) {
  using ResourceStatus = packet_adapters::ResourcePackConversionStatus;
  const char* phase = "world";
  auto rejected = [&] {
    mod.getLogger().warn(
        "MagicStar p2168_bootstrap stage=native_contracts_rejected phase={}",
        phase);
    return false;
  };
  try {
    auto level = ll::service::getLevel();
    if (!level) return rejected();
    const auto directory = mod.getDataDir() / "p2168-bootstrap-abi";
    std::filesystem::create_directories(directory);
    auto export_body = [&](std::string_view name, std::string_view body) {
      std::ofstream file(directory / std::string(name), std::ios::binary);
      file.write(body.data(), static_cast<std::streamsize>(body.size()));
      file.close();
      return static_cast<bool>(file);
    };
    auto native_roundtrip = [](MinecraftPacketIds id, std::string_view body) {
      auto decoded = MinecraftPackets::createPacket(id);
      if (!decoded || decoded->getId() != id) return false;
      ReadOnlyBinaryStream input(body, false);
      if (!decoded->_read(input) || input.mHasOverflowed ||
          input.mReadPointer != body.size()) {
        return false;
      }
      BinaryStream encoded;
      decoded->write(encoded);
      return encoded.mBuffer == body;
    };
    phase = "resource_output";
    for (auto id : {MinecraftPacketIds::ResourcePacksInfo,
                    MinecraftPacketIds::ResourcePackStack,
                    MinecraftPacketIds::ResourcePackDataInfo,
                    MinecraftPacketIds::ResourcePackChunkData}) {
      auto native = MinecraftPackets::createPacket(id);
      if (!native || native->getId() != id) return rejected();
      BinaryStream source;
      native->write(source);
      if (!native_roundtrip(id, source.mBuffer)) return rejected();
      std::string target;
      ResourceStatus status;
      switch (id) {
        case MinecraftPacketIds::ResourcePacksInfo:
          status = packet_adapters::ConvertP2225ResourcePacksInfoToP2168(
              source.mBuffer, target);
          break;
        case MinecraftPacketIds::ResourcePackStack:
          status = packet_adapters::ConvertP2225ResourcePackStackToP2168(
              source.mBuffer, target);
          break;
        case MinecraftPacketIds::ResourcePackDataInfo:
          status = packet_adapters::ConvertP2225ResourcePackDataInfoToP2168(
              source.mBuffer, target);
          break;
        case MinecraftPacketIds::ResourcePackChunkData:
          status = packet_adapters::ConvertP2225ResourcePackChunkDataToP2168(
              source.mBuffer, target);
          break;
        default:
          return rejected();
      }
      if (status != ResourceStatus::Converted || target != source.mBuffer ||
          !export_body(std::to_string(static_cast<int>(id)) + ".target.bin",
                       target)) {
        return rejected();
      }
    }
    phase = "resource_input";
    for (auto id : {MinecraftPacketIds::ResourcePackClientResponse,
                    MinecraftPacketIds::ResourcePackChunkRequest}) {
      auto native = MinecraftPackets::createPacket(id);
      if (!native || native->getId() != id) return rejected();
      BinaryStream source;
      native->write(source);
      // Both primary-client headers fit one canonical byte.
      std::string frame(1, static_cast<char>(id));
      frame += source.mBuffer;
      std::string target;
      auto status =
          id == MinecraftPacketIds::ResourcePackClientResponse
              ? packet_adapters::ConvertP2168ResourcePackResponseFrameToP2225(
                    frame, target)
              : packet_adapters::
                    ConvertP2168ResourcePackChunkRequestFrameToP2225(frame,
                                                                     target);
      if (status != ResourceStatus::Converted || target != frame ||
          !native_roundtrip(id, std::string_view(target).substr(1)) ||
          !export_body(std::to_string(static_cast<int>(id)) + ".native.bin",
                       source.mBuffer)) {
        return rejected();
      }
    }
    phase = "world_version";
    auto world_version =
        level->getLevelData().getBaseGameVersion().mSemVersion->asString();
    mod.getLogger().info(
        "MagicStar p2168_bootstrap stage=world_version version={}", world_version);
    if (world_version != "*") {
      return rejected();
    }
    phase = "start_game_factory";
    auto native = MinecraftPackets::createPacket(MinecraftPacketIds::StartGame);
    if (!native || native->getId() != MinecraftPacketIds::StartGame) {
      return rejected();
    }
    auto& start_game = static_cast<StartGamePacket&>(*native);
    // Factory defaults contain an invalid version. Seed this fixture with the
    // ANY policy already established for the actual vanilla world above.
    auto& fixture_version = start_game.mSettings->mBaseGameVersion.get();
    fixture_version.mSemVersion->mValidVersion = true;
    fixture_version.mSemVersion->mAnyVersion = true;
    fixture_version.mNeverCompatible = false;
    start_game.mBlockNetworkIdsAreHashes = true;
    start_game.mServerEnabledClientSideGeneration = true;
    start_game.mRuntimeId->rawID = 42;
    // Synthetic metadata distinguishes source observation from the rewritten
    // target checksum; actual registry identity was checked above.
    start_game.mServerBlockTypeRegistryChecksum = 0x0123456789abcdefULL;
    BinaryStream source;
    native->write(source);
    phase = "start_game_roundtrip";
    if (!export_body("11.native.bin", source.mBuffer)) return rejected();
    if (!native_roundtrip(MinecraftPacketIds::StartGame, source.mBuffer)) {
      return rejected();
    }
    phase = "vanilla_conversion";
    std::string target;
    packet_adapters::P2225StartGameSourceMetadata metadata;
    if (packet_adapters::ConvertP2225StartGameToP2168Vanilla(
            source.mBuffer, target, metadata, Sha256Lowercase) !=
            packet_adapters::StartGameConversionStatus::Converted ||
        metadata.checksum != static_cast<std::uint64_t>(
                                 start_game.mServerBlockTypeRegistryChecksum) ||
        metadata.block_properties != start_game.mBlockProperties.get().size() ||
        metadata.base_game_version != "*" || !metadata.hashes ||
        !metadata.client_generation) {
      return rejected();
    }
    phase = "wrapper";
    packet_adapters::P1001BodyPacket wrapped(*native, target);
    BinaryStream encoded;
    wrapped.write(encoded);
    if (encoded.mBuffer != target || wrapped.getId() != native->getId() ||
        wrapped.getName() != native->getName() ||
        wrapped.mPriority != native->mPriority ||
        wrapped.mReliability != native->mReliability ||
        wrapped.mSenderSubId != native->mSenderSubId ||
        wrapped.mHandler != native->mHandler ||
        wrapped.mIsHandled != native->mIsHandled ||
        wrapped.mReceiveTimepoint != native->mReceiveTimepoint ||
        wrapped.mCompressible != native->mCompressible) {
      return rejected();
    }
    phase = "synthetic_export";
    if (!export_body("11.native.bin", source.mBuffer) ||
        !export_body("11.target.bin", target)) {
      return rejected();
    }
    mod.getLogger().info(
        "MagicStar p2168_bootstrap stage=native_contracts_verified "
        "resource_outputs=4 resource_inputs=2 start_game_bytes={} "
        "target_bytes={}",
        source.mBuffer.size(), target.size());
    return true;
  } catch (...) {
    return rejected();
  }
}

bool validateP2225ToP2193Startup(ll::mod::NativeMod& mod) {
    try {
        auto level = ll::service::getLevel();
        if (!level || level->getLevelData().getBaseGameVersion().mSemVersion->asString() != "*") {
            return false;
        }
        auto source = MinecraftPackets::createPacket(MinecraftPacketIds::StartGame);
        auto roundtrip = MinecraftPackets::createPacket(MinecraftPacketIds::StartGame);
        if (!source || !roundtrip || source->getId() != MinecraftPacketIds::StartGame ||
            roundtrip->getId() != MinecraftPacketIds::StartGame) return false;
        auto& startGame = static_cast<StartGamePacket&>(*source);
        auto& version = startGame.mSettings->mBaseGameVersion.get();
        version.mSemVersion->mValidVersion = true;
        version.mSemVersion->mAnyVersion = true;
        version.mNeverCompatible = false;
        startGame.mBlockNetworkIdsAreHashes = true;
        startGame.mServerEnabledClientSideGeneration = false;
        BinaryStream body;
        source->write(body);
        ReadOnlyBinaryStream input(std::string_view(body.mBuffer), false);
        if (!roundtrip->_read(input) || input.mHasOverflowed || input.mReadPointer != body.mBuffer.size()) {
            return false;
        }
        BinaryStream reencoded;
        roundtrip->write(reencoded);
        std::string projected;
        if (reencoded.mBuffer != body.mBuffer ||
            packet_adapters::ConvertP2225StartGameToP2193(body.mBuffer, projected) !=
                packet_adapters::StartGameConversionStatus::Converted) return false;
        mod.getLogger().info("MagicStar p2193_start_game stage=native_factory_verified");
        return true;
    } catch (...) {
        return false;
    }
}

namespace {

bool validateLatestResourcePacksAbi(ll::mod::NativeMod& mod) {
    try {
        auto info = MinecraftPackets::createPacket(MinecraftPacketIds::ResourcePacksInfo);
        auto stack = MinecraftPackets::createPacket(MinecraftPacketIds::ResourcePackStack);
        auto response = MinecraftPackets::createPacket(MinecraftPacketIds::ResourcePackClientResponse);
        if (!info || info->getId() != MinecraftPacketIds::ResourcePacksInfo
            || !stack || stack->getId() != MinecraftPacketIds::ResourcePackStack
            || !response || response->getId() != MinecraftPacketIds::ResourcePackClientResponse) { return false; }
        BinaryStream infoBytes;
        info->write(infoBytes);
        std::string legacyInfo;
        if (packet_adapters::convertP2225ResourcePacksInfoToP1001(infoBytes.mBuffer, legacyInfo)
            != packet_adapters::ResourcePackConversionStatus::Converted) { return false; }
        packet_adapters::detail::ResourcePackCursor cursor(infoBytes.mBuffer);
        cursor.skip(20);
        cursor.string();
        auto countOffset = cursor.offset();
        auto count = cursor.var32();
        auto countWidth = cursor.offset() - countOffset;
        if (!cursor.valid() || legacyInfo.size() + countWidth != infoBytes.mBuffer.size() + 2
            || (count == 0 && legacyInfo.size() != infoBytes.mBuffer.size() + 1)) { return false; }
        BinaryStream stackBytes;
        stack->write(stackBytes);
        if (!packet_adapters::validateP2225ResourcePackStack(stackBytes.mBuffer)) { return false; }
        BinaryStream responseBytes;
        response->write(responseBytes);
        auto index = packet_adapters::validateP2225ResourcePackResponse(responseBytes.mBuffer);
        if (!index || static_cast<ResourcePackClientResponsePacket const&>(*response).mResponse.get().index() != *index) {
            return false;
        }
        auto decoded = MinecraftPackets::createPacket(MinecraftPacketIds::ResourcePackClientResponse);
        if (!decoded || decoded->getId() != MinecraftPacketIds::ResourcePackClientResponse) { return false; }
        ReadOnlyBinaryStream input(std::string_view(responseBytes.mBuffer), false);
        if (!decoded->_read(input) || input.mHasOverflowed || input.mReadPointer != responseBytes.mBuffer.size()
            || static_cast<ResourcePackClientResponsePacket const&>(*decoded).mResponse.get().index() != *index) { return false; }
        BinaryStream roundtrip;
        decoded->write(roundtrip);
        if (roundtrip.mBuffer != responseBytes.mBuffer) { return false; }
        mod.getLogger().info("MagicStar latest_resource_packs stage=native_resource_packs_verified packet_id=6 bytes={} target_bytes={} stack_bytes={} response_bytes={} default_index={}",
            infoBytes.mBuffer.size(), legacyInfo.size(), stackBytes.mBuffer.size(), responseBytes.mBuffer.size(), *index);
        return true;
    } catch (...) {}
    mod.getLogger().warn("MagicStar latest_resource_packs stage=native_resource_packs_rejected");
    return false;
}

bool validateLatestPlayerAuthInputAbi(ll::mod::NativeMod& mod) {
    static_assert(static_cast<int>(PlayerAuthInputPacketPayload::InputData::InputNum) == 66);
    static_assert(static_cast<int>(NewInteractionModel::Count) == 3);
    try {
        auto canonical = MinecraftPackets::createPacket(MinecraftPacketIds::PlayerAuthInputPacket);
        if (!canonical || canonical->getId() != MinecraftPacketIds::PlayerAuthInputPacket) { return false; }
        BinaryStream body;
        canonical->write(body);
        auto layout = packet_adapters::validateP2225OrdinaryPlayerAuthInputBody(body.mBuffer);
        if (!layout) {
            auto const& payload = static_cast<PlayerAuthInputPacket const&>(*canonical);
            mod.getLogger().warn(
                "MagicStar latest_player_input stage=native_format_rejected bytes={} serialization_mode={} input_mode={} play_mode={} interaction_model={}",
                body.mBuffer.size(), static_cast<int>(canonical->getSerializationMode()),
                static_cast<int>(payload.mInputMode), static_cast<int>(payload.mPlayMode),
                static_cast<int>(payload.mNewInteractionModel)
            );
            return false;
        }
        auto decoded = MinecraftPackets::createPacket(MinecraftPacketIds::PlayerAuthInputPacket);
        if (!decoded || decoded->getId() != MinecraftPacketIds::PlayerAuthInputPacket) { return false; }
        ReadOnlyBinaryStream input(std::string_view(body.mBuffer), false);
        if (!decoded->_read(input) || input.mHasOverflowed || input.mReadPointer != body.mBuffer.size()) {
            mod.getLogger().warn("MagicStar latest_player_input stage=native_read_rejected bytes={} consumed={} overflow={}",
                body.mBuffer.size(), input.mReadPointer, input.mHasOverflowed);
            return false;
        }
        auto const& originalFlags = static_cast<PlayerAuthInputPacket const&>(*canonical).mInputData.get().mContainer;
        auto const& decodedFlags = static_cast<PlayerAuthInputPacket const&>(*decoded).mInputData.get().mContainer;
        if (layout->interactionModel != static_cast<std::uint32_t>(static_cast<PlayerAuthInputPacket const&>(*canonical).mNewInteractionModel)
            || layout->interactionModel != static_cast<std::uint32_t>(static_cast<PlayerAuthInputPacket const&>(*decoded).mNewInteractionModel)) {
            mod.getLogger().warn("MagicStar latest_player_input stage=native_model_rejected");
            return false;
        }
        for (std::size_t index = 0; index < layout->flags.size(); ++index) {
            if (originalFlags.test(index) != layout->flags[index]
                || decodedFlags.test(index) != layout->flags[index]) {
                mod.getLogger().warn("MagicStar latest_player_input stage=native_flags_rejected");
                return false;
            }
        }
        BinaryStream roundtrip;
        decoded->write(roundtrip);
        if (roundtrip.mBuffer != body.mBuffer) {
            mod.getLogger().warn("MagicStar latest_player_input stage=native_roundtrip_rejected");
            return false;
        }
        std::string blockFrame;
        packet_adapters::wire::appendVarUInt32(blockFrame, 144);
        blockFrame.append(32, char{0});
        auto flags = std::uint64_t{1} << 35;
        do {
            auto octet = static_cast<std::uint8_t>(flags & 127);
            flags >>= 7;
            blockFrame.push_back(static_cast<char>(octet | (flags ? 128 : 0)));
        } while (flags);
        blockFrame.append({1, 0, 1});
        blockFrame.append(8, char{0});
        blockFrame.push_back(1);
        blockFrame.append(12, char{0});
        packet_adapters::wire::appendVarUInt32(blockFrame, 10);
        for (auto action : {0U, 2U, 36U, 52U, 54U}) {
            for (auto field : {action, 2U, 128U, 4U, 2U}) {
                packet_adapters::wire::appendVarUInt32(blockFrame, field);
            }
        }
        blockFrame.append(28, char{0});
        std::string blockTarget;
        if (packet_adapters::convertP1001PlayerAuthInputToP2225(blockFrame, blockTarget)
            != packet_adapters::PlayerAuthInputConversionStatus::Converted) { return false; }
        std::size_t blockHeader = 0;
        if (packet_adapters::wire::readVarUInt<std::uint32_t>(blockTarget, blockHeader) != 144) { return false; }
        auto blockNative = MinecraftPackets::createPacket(MinecraftPacketIds::PlayerAuthInputPacket);
        if (!blockNative) { return false; }
        ReadOnlyBinaryStream blockInput(std::string_view(blockTarget).substr(blockHeader), false);
        if (!blockNative->_read(blockInput) || blockInput.mHasOverflowed
            || blockInput.mReadPointer != blockTarget.size() - blockHeader) { return false; }
        BinaryStream blockWritten;
        blockNative->write(blockWritten);
        if (blockWritten.mBuffer != std::string_view(blockTarget).substr(blockHeader)) { return false; }
        mod.getLogger().info("MagicStar latest_player_input stage=native_block_actions_verified actions=5");
        mod.getLogger().info("MagicStar latest_player_input stage=native_factory_verified bytes={} flags_count={} interaction_model={}",
            body.mBuffer.size(), layout->flagsCount, layout->interactionModel);
        return true;
    } catch (...) {}
    mod.getLogger().warn("MagicStar latest_player_input stage=native_factory_rejected");
    return false;
}

bool validateLatestChunkAbi(ll::mod::NativeMod& mod) {
    auto& logger = mod.getLogger();
    for (auto id : {MinecraftPacketIds::FullChunkData, MinecraftPacketIds::SubChunkPacket,
                    MinecraftPacketIds::SubChunkRequestPacket, MinecraftPacketIds::ClientCacheStatus}) {
        std::size_t bodySize = 0;
        std::size_t targetSize = 0;
        auto status = packet_adapters::P2225ChunkConversionStatus::Malformed;
        auto rejected = [&](char const* phase) {
            logger.warn("MagicStar latest_chunks stage=native_factory_rejected packet_id={} phase={} status={} bytes={} target_bytes={}",
                static_cast<int>(id), phase, static_cast<int>(status), bodySize, targetSize);
            return false;
        };
        try {
            auto native = MinecraftPackets::createPacket(id);
            if (!native || native->getId() != id) { return rejected("factory"); }
            BinaryStream body;
            native->write(body);
            bodySize = body.mBuffer.size();
            auto decoded = MinecraftPackets::createPacket(id);
            if (!decoded || decoded->getId() != id) { return rejected("read_factory"); }
            ReadOnlyBinaryStream input(std::string_view(body.mBuffer), false);
            if (!decoded->_read(input) || input.mHasOverflowed || input.mReadPointer != bodySize) { return rejected("read"); }
            BinaryStream roundtrip;
            decoded->write(roundtrip);
            if (roundtrip.mBuffer != body.mBuffer) { return rejected("roundtrip"); }
            std::string target;
            if (id == MinecraftPacketIds::FullChunkData) {
                status = packet_adapters::convertP2225LevelChunkToP1001(body.mBuffer, target);
            } else if (id == MinecraftPacketIds::SubChunkPacket) {
                status = packet_adapters::convertP2225SubChunkToP1001(body.mBuffer, target);
            } else {
                if (id == MinecraftPacketIds::ClientCacheStatus
                    && (bodySize != 1 || static_cast<unsigned char>(body.mBuffer[0]) > 1
                        || (body.mBuffer[0] != 0) != static_cast<bool>(static_cast<ClientCacheStatusPacket const&>(*native).mEnabled))) {
                    return rejected("cache_framing");
                }
                std::string frame;
                packet_adapters::wire::appendVarUInt32(frame, static_cast<std::uint32_t>(id));
                auto headerSize = frame.size();
                frame.append(body.mBuffer);
                status = packet_adapters::convertP1001ChunkControlToP2225(frame, target);
                if (status != packet_adapters::P2225ChunkConversionStatus::Converted) { return rejected("control"); }
                if (id == MinecraftPacketIds::SubChunkRequestPacket) {
                    if (target != frame) { return rejected("request_bytes"); }
                } else {
                    if (target.size() != headerSize + 1 || target.back() != 0) { return rejected("cache_false"); }
                    ReadOnlyBinaryStream uncached(std::string_view(target).substr(headerSize), false);
                    if (!decoded->_read(uncached) || uncached.mHasOverflowed || uncached.mReadPointer != 1
                        || static_cast<ClientCacheStatusPacket const&>(*decoded).mEnabled) { return rejected("cache_read"); }
                    BinaryStream falseRoundtrip;
                    decoded->write(falseRoundtrip);
                    if (falseRoundtrip.mBuffer != std::string(1, '\0')) { return rejected("cache_write"); }
                }
                target.erase(0, headerSize);
            }
            targetSize = target.size();
            if (status != packet_adapters::P2225ChunkConversionStatus::Converted) { return rejected("conversion"); }
            logger.info("MagicStar latest_chunks stage=native_factory_verified packet_id={} bytes={} target_bytes={}",
                static_cast<int>(id), bodySize, targetSize);
        } catch (...) { return rejected("exception"); }
    }
    try {
        auto native = MinecraftPackets::createPacket(MinecraftPacketIds::SubChunkPacket);
        if (!native) { return false; }
        auto& subchunk = static_cast<SubChunkPacket&>(*native);
        subchunk.mCacheEnabled = false;
        subchunk.mCenterPos = SubChunkPos{0, 4, 0};
        auto const& rows = packet_adapters::detail::kP2225BlockProjectionRows;
        auto changed = std::find_if(rows.begin(), rows.end(), [](auto const& row) {
            return row.target <= 0xffffffffULL && row.target != row.source;
        });
        if (changed == rows.end()) { return false; }
        std::string storage{"\x09\x01\x04\x01", 4};
        packet_adapters::wire::appendVarUInt32(storage, (changed->source << 1) ^ (0U - (changed->source >> 31)));
        SubChunkPacketPayload::SubChunkPacketData entry;
        entry.mResult = SubChunkPacketPayload::SubChunkRequestResult::Success;
        entry.mSerializedSubChunk = storage;
        entry.mBlobId.get().reset();
        subchunk.mSubChunkData.get().push_back(entry);
        BinaryStream body;
        native->write(body);
        auto decoded = MinecraftPackets::createPacket(MinecraftPacketIds::SubChunkPacket);
        if (!decoded) { return false; }
        ReadOnlyBinaryStream input(std::string_view(body.mBuffer), false);
        if (!decoded->_read(input) || input.mHasOverflowed || input.mReadPointer != body.mBuffer.size()) { return false; }
        BinaryStream roundtrip;
        decoded->write(roundtrip);
        if (roundtrip.mBuffer != body.mBuffer) { return false; }
        std::string target;
        if (packet_adapters::convertP2225SubChunkToP1001(body.mBuffer, target)
                != packet_adapters::P2225ChunkConversionStatus::Converted) { return false; }
        packet_adapters::detail::P2225ChunkCursor cursor(target);
        (void)cursor.byte();
        for (unsigned field = 0; field < 4; ++field) { (void)cursor.signed32(); }
        (void)cursor.take(8);
        auto view = packet_adapters::NetworkSubChunkView::readPrefix(cursor.slice());
        if (!cursor.valid() || !view || view->blockNetworkId(0, 0) != changed->target) { return false; }
        logger.info("MagicStar latest_block_projection stage=native_subchunk_verified bytes={} target_bytes={}",
            body.mBuffer.size(), target.size());
    } catch (...) { return false; }
    try {
        auto rejected = [&](char const* phase) {
            logger.warn("MagicStar latest_chunks stage=native_optional_data_rejected phase={}", phase);
            return false;
        };
        auto native = MinecraftPackets::createPacket(MinecraftPacketIds::SubChunkPacket);
        if (!native) { return rejected("factory"); }
        auto& subchunk = static_cast<SubChunkPacket&>(*native);
        subchunk.mCacheEnabled = false;
        subchunk.mDimensionType = DimensionType{0};
        subchunk.mCenterPos = SubChunkPos{0, 4, 0};
        // Empty optional data is valid for failure and all-air results, while a
        // successful storage response must still contain a readable V9 prefix.
        std::string expected{"\0\0\0\x08\0\x05\0\0\0", 9};
        for (unsigned result = 2; result <= 6; ++result) {
            SubChunkPacketPayload::SubChunkPacketData entry;
            entry.mResult = static_cast<SubChunkPacketPayload::SubChunkRequestResult>(result);
            auto y = static_cast<schar>(static_cast<int>(result) - 4);
            entry.mSubChunkPosOffset->mY = y;
            entry.mBlobId.get().reset();
            subchunk.mSubChunkData.get().push_back(entry);
            expected.append({'\0', static_cast<char>(y), '\0', static_cast<char>(result), '\0', '\0', '\0'});
        }
        BinaryStream body;
        native->write(body);
        auto decoded = MinecraftPackets::createPacket(MinecraftPacketIds::SubChunkPacket);
        if (!decoded) { return rejected("read_factory"); }
        ReadOnlyBinaryStream input(std::string_view(body.mBuffer), false);
        if (!decoded->_read(input) || input.mHasOverflowed || input.mReadPointer != body.mBuffer.size()) { return rejected("read"); }
        BinaryStream roundtrip;
        decoded->write(roundtrip);
        if (roundtrip.mBuffer != body.mBuffer) { return rejected("roundtrip"); }
        std::string target;
        std::uint32_t reasons = 0;
        auto conversion = packet_adapters::convertP2225SubChunkToP1001(body.mBuffer, target, &reasons);
        if (conversion != packet_adapters::P2225ChunkConversionStatus::Converted || reasons != 0 || target != expected) {
            auto mismatch = std::mismatch(target.begin(), target.end(), expected.begin(), expected.end());
            logger.warn("MagicStar latest_chunks stage=native_optional_data_mismatch status={} reasons={} bytes={} target_bytes={} expected_bytes={} prefix_bytes={}",
                static_cast<int>(conversion), reasons, body.mBuffer.size(), target.size(), expected.size(),
                static_cast<std::size_t>(mismatch.first - target.begin()));
            return rejected("conversion");
        }
        for (std::size_t end = 0; end < body.mBuffer.size(); ++end) {
            if (packet_adapters::convertP2225SubChunkToP1001(std::string_view(body.mBuffer).substr(0, end), target)
                    == packet_adapters::P2225ChunkConversionStatus::Converted || target != expected) { return rejected("truncation"); }
        }
        subchunk.mSubChunkData.get().front().mResult = SubChunkPacketPayload::SubChunkRequestResult::Success;
        BinaryStream missingStorage;
        native->write(missingStorage);
        if (packet_adapters::convertP2225SubChunkToP1001(missingStorage.mBuffer, target, &reasons)
                != packet_adapters::P2225ChunkConversionStatus::Unsupported || reasons != 4 || target != expected) { return rejected("missing_storage"); }
        logger.info("MagicStar latest_chunks stage=native_optional_data_verified entries=5 bytes={} target_bytes={}",
            body.mBuffer.size(), expected.size());
    } catch (...) { return false; }
    for (auto id : {MinecraftPacketIds::UpdateBlock, MinecraftPacketIds::UpdateBlockSynced,
                    MinecraftPacketIds::UpdateSubChunkBlocks}) {
        try {
            auto native = MinecraftPackets::createPacket(id);
            if (!native || native->getId() != id) { return false; }
            auto const& rows = packet_adapters::detail::kP2225BlockProjectionRows;
            auto changed = std::find_if(rows.begin(), rows.end(), [](auto const& row) {
                return row.target <= 0xffffffffULL && row.target != row.source;
            });
            if (changed == rows.end()) { return false; }
            if (id == MinecraftPacketIds::UpdateBlock) {
                static_cast<UpdateBlockPacket&>(*native).mRuntimeId = changed->source;
            } else if (id == MinecraftPacketIds::UpdateBlockSynced) {
                static_cast<UpdateBlockSyncedPacket&>(*native).mRuntimeId = changed->source;
            } else {
                UpdateSubChunkNetworkBlockInfo entry{};
                entry.mRuntimeId = changed->source;
                static_cast<UpdateSubChunkBlocksPacket&>(*native).mBlocksChanged->mStandards.get().push_back(entry);
            }
            BinaryStream body;
            native->write(body);
            auto decoded = MinecraftPackets::createPacket(id);
            if (!decoded) { return false; }
            ReadOnlyBinaryStream input(std::string_view(body.mBuffer), false);
            if (!decoded->_read(input) || input.mHasOverflowed || input.mReadPointer != body.mBuffer.size()) { return false; }
            BinaryStream roundtrip;
            decoded->write(roundtrip);
            if (roundtrip.mBuffer != body.mBuffer) { return false; }
            std::string target;
            if (packet_adapters::convertP2225BlockUpdateToP1001(static_cast<std::uint32_t>(id), body.mBuffer, target)
                != packet_adapters::P2225ChunkConversionStatus::Converted) { return false; }
            packet_adapters::detail::P2225ChunkCursor cursor(target);
            for (unsigned axis = 0; axis < 3; ++axis) { (void)cursor.signed32(); }
            if (id == MinecraftPacketIds::UpdateSubChunkBlocks) {
                if (cursor.var32() != 1) { return false; }
                for (unsigned axis = 0; axis < 3; ++axis) { (void)cursor.signed32(); }
            }
            if (cursor.var32() != changed->target || !cursor.valid()) { return false; }
            logger.info("MagicStar latest_block_projection stage=native_update_verified packet_id={} bytes={} target_bytes={}",
                static_cast<int>(id), body.mBuffer.size(), target.size());
        } catch (...) { return false; }
    }
    return true;
}

bool validateLatestInventoryAbi(ll::mod::NativeMod& mod) {
    auto& logger = mod.getLogger();
    try {
        static_assert(static_cast<int>(MinecraftPacketIds::ItemStackRequest) == 147);
        auto hex = [](std::string_view digits) {
            std::string bytes;
            auto nibble = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
            for (std::size_t index = 0; index < digits.size(); index += 2) {
                bytes.push_back(static_cast<char>((nibble(digits[index]) << 4) | nibble(digits[index + 1])));
            }
            return bytes;
        };
        auto source = hex("0101020e96010101403c0000011d017856341202000000000000");
        auto expected = hex("0101020c0e9601010101403c0000ffffffff1d017856341202000000000000000000");
        std::string target;
        if (packet_adapters::convertP1001ItemStackRequestBodyToP2225(source, target)
                != packet_adapters::ItemStackRequestConversionStatus::Converted || target != expected) { return false; }
        for (unsigned iteration = 0; iteration < 2; ++iteration) {
            auto native = MinecraftPackets::createPacket(MinecraftPacketIds::ItemStackRequest);
            if (!native) { return false; }
            ReadOnlyBinaryStream input(std::string_view(target), false);
            if (!native->_read(input) || input.mHasOverflowed || input.mReadPointer != target.size()) { return false; }
            BinaryStream written;
            native->write(written);
            if (written.mBuffer != expected) { return false; }
            target = written.mBuffer;
        }
        logger.info("MagicStar latest_inventory_request stage=native_verified requests=1 actions=2 bytes={} target_bytes={}",
            source.size(), target.size());
        ItemStack stone;
        stone.reinit(std::string_view{"minecraft:stone"}, 2, 0);
        if (stone.isNull()) { return false; }
        auto identity = native::ResolveNumericItem(stone.getId(), 0);
        if (!identity || identity->identifier != "minecraft:stone") {
            logger.warn("MagicStar latest_inventory_request stage=results_guard_rejected phase=item_identity resolved={} named={} item_id={}",
                identity.has_value(), identity && identity->identifier == "minecraft:stone", stone.getId());
            return false;
        }
        auto oldBlock = packet_adapters::projectP2225BlockNetworkIdToP1001(identity->blockNetworkId);
        if (!oldBlock) {
            logger.warn("MagicStar latest_inventory_request stage=results_guard_rejected phase=block_identity block_id={}", identity->blockNetworkId);
            return false;
        }
        auto signedVar = [](std::string& bytes, std::uint32_t bits) {
            packet_adapters::wire::appendVarUInt32(bytes, (bits << 1) ^ (0U - (bits >> 31)));
        };
        for (unsigned itemCount : {0U, 1U, 2U}) {
            std::string results("\1\1\1\x13", 4);
            packet_adapters::wire::appendVarUInt32(results, itemCount);
            std::string expectedResults("\1\1\1\x12\x14", 5);
            packet_adapters::wire::appendVarUInt32(expectedResults, itemCount);
            for (unsigned index = 0; index < itemCount; ++index) {
                signedVar(results, static_cast<std::uint32_t>(static_cast<std::int32_t>(stone.getId())));
                results.append("\2\0\0", 3);
                signedVar(results, *oldBlock);
                results.push_back(10); results.append(10, '\0');
                expectedResults.append("\1\1", 2);
                packet_adapters::wire::appendVarUInt32(expectedResults, 15);
                expectedResults.append("minecraft:stone");
                expectedResults.append("\0\2\0", 3);
                packet_adapters::wire::appendVarUInt32(expectedResults, identity->blockNetworkId);
                expectedResults.push_back(10); expectedResults.append(10, '\0');
            }
            results.append("\1\0\0\0\0\0", 6);
            expectedResults.append("\1\0\0\0\0\0", 6);
            auto resultStatus = packet_adapters::convertP1001ItemStackRequestBodyToP2225(
                results, target, nullptr, native::ResolveNumericItem);
            if (itemCount == 0) {
                if (resultStatus != packet_adapters::ItemStackRequestConversionStatus::Unsupported) { return false; }
                continue;
            }
            if (resultStatus != packet_adapters::ItemStackRequestConversionStatus::Converted || target != expectedResults) {
                logger.warn("MagicStar latest_inventory_request stage=results_guard_rejected phase=conversion items={} status={} bytes={} target_bytes={} expected_bytes={}",
                    itemCount, static_cast<int>(resultStatus), results.size(), target.size(), expectedResults.size());
                return false;
            }
            auto native = MinecraftPackets::createPacket(MinecraftPacketIds::ItemStackRequest);
            if (!native) { return false; }
            ReadOnlyBinaryStream input(std::string_view(target), false);
            if (!native->_read(input) || input.mHasOverflowed || input.mReadPointer != target.size()) {
                logger.warn("MagicStar latest_inventory_request stage=results_guard_rejected phase=native_read items={} consumed={} bytes={}",
                    itemCount, input.mReadPointer, target.size());
                return false;
            }
            BinaryStream written;
            native->write(written);
            if (written.mBuffer != expectedResults) {
                auto mismatch = std::mismatch(written.mBuffer.begin(), written.mBuffer.end(), expectedResults.begin(), expectedResults.end());
                logger.warn("MagicStar latest_inventory_request stage=results_guard_rejected phase=native_write items={} bytes={} expected_bytes={} common_prefix={}",
                    itemCount, written.mBuffer.size(), expectedResults.size(), static_cast<std::size_t>(mismatch.first - written.mBuffer.begin()));
                return false;
            }
            for (std::size_t end = 0; end < results.size(); ++end) {
                if (packet_adapters::convertP1001ItemStackRequestBodyToP2225(
                        std::string_view(results).substr(0, end), target, nullptr, native::ResolveNumericItem)
                        == packet_adapters::ItemStackRequestConversionStatus::Converted || target != expectedResults) { return false; }
            }
            logger.info("MagicStar latest_inventory_request stage=native_results_verified items={} bytes={} target_bytes={}",
                itemCount, results.size(), target.size());
        }
    } catch (...) {
        logger.warn("MagicStar latest_inventory_request stage=native_rejected");
        return false;
    }
    for (auto id : {MinecraftPacketIds::InventoryContent, MinecraftPacketIds::InventorySlot,
                    MinecraftPacketIds::ItemStackResponse}) {
        std::size_t bodySize = 0;
        std::size_t targetSize = 0;
        auto status = packet_adapters::P2225InventoryConversionStatus::Malformed;
        char const* phase = "factory";
        auto rejected = [&] {
            logger.warn("MagicStar latest_inventory stage=native_factory_rejected packet_id={} phase={} status={} bytes={} target_bytes={}",
                static_cast<int>(id), phase, static_cast<int>(status), bodySize, targetSize);
            return false;
        };
        try {
            auto native = MinecraftPackets::createPacket(id);
            if (!native || native->getId() != id) { return rejected(); }
            auto verify = [&] {
                phase = "write";
                BinaryStream body;
                native->write(body);
                bodySize = body.mBuffer.size();
                targetSize = 0;
                if (id == MinecraftPacketIds::InventorySlot) {
                    phase = "slot_container_byte";
                    auto window = static_cast<std::uint8_t>(static_cast<InventorySlotPacket const&>(*native).mInventoryId);
                    if (body.mBuffer.empty() || static_cast<std::uint8_t>(body.mBuffer.front()) != window) { return false; }
                }
                phase = "read_factory";
                auto decoded = MinecraftPackets::createPacket(id);
                if (!decoded || decoded->getId() != id) { return false; }
                phase = "read";
                ReadOnlyBinaryStream input(std::string_view(body.mBuffer), false);
                if (!decoded->_read(input) || input.mHasOverflowed || input.mReadPointer != bodySize) { return false; }
                phase = "roundtrip";
                BinaryStream roundtrip;
                decoded->write(roundtrip);
                if (roundtrip.mBuffer != body.mBuffer) { return false; }
                phase = "conversion";
                std::string target;
                if (id == MinecraftPacketIds::InventoryContent) {
                    status = packet_adapters::convertP2225InventoryContentToP1001(body.mBuffer, target);
                } else if (id == MinecraftPacketIds::InventorySlot) {
                    status = packet_adapters::convertP2225InventorySlotToP1001(body.mBuffer, target);
                } else {
                    status = packet_adapters::convertP2225ItemStackResponseToP1001(body.mBuffer, target);
                }
                targetSize = target.size();
                if (status != packet_adapters::P2225InventoryConversionStatus::Converted) { return false; }
                if (id == MinecraftPacketIds::InventoryContent
                    && !static_cast<InventoryContentPacket const&>(*native).mSlots.get().empty()) {
                    phase = "nonempty_net_id";
                    auto const& slots = static_cast<InventoryContentPacket const&>(*decoded).mSlots.get();
                    if (slots.size() != 1 || slots.front().isNull() || slots.front().mStackSize != 2
                        || targetSize != bodySize + 1) { return false; }
                }
                return true;
            };
            if (!verify()) { return rejected(); }
            logger.info("MagicStar latest_inventory stage=native_factory_verified packet_id={} bytes={} target_bytes={}",
                static_cast<int>(id), bodySize, targetSize);
#if MAGICSTAR_MANAGED_RAKNET_LAB
            if (id == MinecraftPacketIds::InventorySlot) {
                phase = "player_storage";
                ItemStack air;
                auto& slot = static_cast<InventorySlotPacket&>(*native);
                slot.mFullContainerName->reset();
                for (const auto window : {ContainerID::Inventory, ContainerID::Offhand}) {
                    slot.mInventoryId = window;
                    const auto index = window == ContainerID::Inventory ? 6U : 0U;
                    slot.mSlot = index;
                    slot.mStorageItem->reset();
                    std::string expected(6, '\0');
                    expected[0] = static_cast<char>(window);
                    expected[1] = static_cast<char>(index);
                    for (unsigned form = 0; form < 2; ++form) {
                        if (form) slot.mStorageItem->emplace(air);
                        if (!verify()) return rejected();
                        BinaryStream bytes;
                        native->write(bytes);
                        std::string projected;
                        packet_adapters::P2225InventorySlotView view;
                        if (!packet_adapters::ReadP2225InventorySlot(bytes.mBuffer, view) ||
                            view.window_id != static_cast<std::uint8_t>(window) ||
                            view.container || view.items().size() != 1 + form ||
                            packet_adapters::ConvertP2225InventorySlotToP944(
                                bytes.mBuffer, projected, nullptr, packet_adapters::Legacy924Or944::P924, 819) !=
                                packet_adapters::P944InventoryStatus::Converted ||
                            projected != expected) return rejected();
                    }
                    logger.info("MagicStar latest_inventory stage=slot_clear_verified protocol=819 window={} forms=2",
                                static_cast<int>(window));
                }
            }
#endif
            if (id == MinecraftPacketIds::InventoryContent) {
                phase = "stone_init";
                ItemStack item;
                item.reinit(std::string_view{"minecraft:stone"}, 2, 0);
                if (item.isNull()) { return rejected(); }
                item.serverInitNetId();
                auto& content = static_cast<InventoryContentPacket&>(*native);
                content.mFullContainerName->mName = ContainerEnumName::InventoryContainer;
                content.mSlots.get().emplace_back(item);
                if (!verify()) { return rejected(); }
                logger.info("MagicStar latest_inventory stage=native_nonempty_verified packet_id={} bytes={} target_bytes={}",
                    static_cast<int>(id), bodySize, targetSize);
            }
        } catch (...) { return rejected(); }
    }
    return true;
}

bool validateLatestInventoryTransactionAbi(ll::mod::NativeMod& mod) {
    using Status = packet_adapters::P2225InventoryConversionStatus;
    char const* phase = "factory";
    std::size_t bytes = 0;
    std::size_t targetBytes = 0;
    try {
        auto native = MinecraftPackets::createPacket(MinecraftPacketIds::InventoryTransaction);
        if (!native || native->getId() != MinecraftPacketIds::InventoryTransaction) { return false; }
        auto& transaction = static_cast<InventoryTransactionPacket&>(*native);
        auto verify = [&](unsigned expectedVariant, unsigned expectedActions) {
            phase = "native_roundtrip";
            BinaryStream body;
            native->write(body);
            bytes = body.mBuffer.size();
            auto decoded = MinecraftPackets::createPacket(MinecraftPacketIds::InventoryTransaction);
            if (!decoded) { return false; }
            ReadOnlyBinaryStream input(std::string_view(body.mBuffer), false);
            if (!decoded->_read(input) || input.mHasOverflowed || input.mReadPointer != bytes) { return false; }
            BinaryStream roundtrip;
            decoded->write(roundtrip);
            if (body.mBuffer != roundtrip.mBuffer) { return false; }
            phase = "conversion";
            std::string target;
            if (packet_adapters::convertP2225InventoryTransactionToP1001(body.mBuffer, target) != Status::Converted) { return false; }
            if (expectedActions == 0) {
                std::string inbound;
                if (packet_adapters::convertP1001InventoryTransactionBodyToP2225(target, inbound) != Status::Converted
                    || inbound != body.mBuffer) { return false; }
            }
            targetBytes = target.size();
            packet_adapters::detail::P2225InventoryCursor old(target);
            auto request = old.signed32();
            auto legacy = old.boolean();
            auto hasType = old.boolean();
            auto variant = old.var32();
            auto hasActions = old.boolean();
            auto actions = old.var32();
            if (request != 0 || legacy || !hasType || variant != expectedVariant || !hasActions || actions != expectedActions) {
                mod.getLogger().warn(
                    "MagicStar latest_transaction stage=guard_mismatch variant={} expected_variant={} actions={} expected_actions={} native_variant={} native_type={}",
                    variant, expectedVariant, actions, expectedActions, transaction.mVariantTransaction.get().index(),
                    transaction.mTransaction.get() ? static_cast<int>(transaction.mTransaction.get()->mType) : -1);
                return false;
            }
            if (!old.valid() || (expectedActions == 0 && !old.finished())) { return false; }
            if (targetBytes < bytes + 2 + expectedActions * 2) { return false; }
            mod.getLogger().info(
                "MagicStar latest_transaction stage=native_verified variant={} actions={} bytes={} target_bytes={}",
                expectedVariant, expectedActions, bytes, targetBytes);
            return true;
        };
        if (!verify(0, 0)) { throw 0; }
        transaction.mTransaction = ComplexInventoryTransaction::fromType(
            ComplexInventoryTransaction::Type::InventoryMismatch,
            std::get<NormalTransactionData>(transaction.mVariantTransaction.get()).mTransaction.get());
        transaction.mVariantTransaction.get().emplace<InventoryMismatchData>();
        if (!transaction.mTransaction.get()) { throw 0; }
        if (!verify(1, 0)) { throw 0; }
        transaction.mTransaction = ComplexInventoryTransaction::fromType(
            ComplexInventoryTransaction::Type::NormalTransaction, transaction.mTransaction.get()->mTransaction.get());
        transaction.mVariantTransaction.get().emplace<NormalTransactionData>();
        if (!transaction.mTransaction.get()) { throw 0; }
        ItemStack stone;
        stone.reinit(std::string_view{"minecraft:stone"}, 2, 0);
        if (stone.isNull()) { throw 0; }
        stone.serverInitNetId();
        ItemStack air;
        InventorySource source;
        source.mType = InventorySourceType::ContainerInventory;
        source.mContainerId = ContainerID::Inventory;
        source.mFlags = InventorySource::InventorySourceFlags::NoFlag;
        InventoryAction action(source, 0, stone, air);
        transaction.mTransaction.get()->mTransaction->addAction(action);
        if (!verify(0, 1)) { throw 0; }
        phase = "use_item_and_embedded";
        packet_adapters::P1001TransactionResolvers resolvers{
            native::ResolveNumericItem,
            [](auto const&) -> std::optional<std::uint32_t> { return 2150698529U; }
        };
        // Independent pinned Go writers generated these two standalone uses and
        // one input containing interaction, durability request and block actions.
        std::array fixtures{
            std::string_view("\x00\x00\x01\x02\x01\x00\x00\x01\x06\x80\x01\x09\x01\x00\x01\x00\x40\x00\x00\x01\x00\x0e\xa1\x9c\xc4\x81\x08\x0a\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\xa1\x9c\xc4\x81\x08\x01\x00", 69),
            std::string_view("\x00\x00\x01\x02\x01\x00\x04\x01\x06\x80\x01\x09\x01\x00\x01\x00\x40\x00\x00\x01\x00\x0e\xa1\x9c\xc4\x81\x08\x0a\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\xa1\x9c\xc4\x81\x08\x01\x00", 69),
            std::string_view("\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x80\x80\x80\x80\xc0\x03\x01\x00\x01\x00\x00\x00\x00\x00\x00\x00\x00\x11\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x02\x01\x06\x80\x01\x09\x02\x00\x01\x00\x40\x00\x00\x01\x00\x0e\xa1\x9c\xc4\x81\x08\x0a\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\xa1\x9c\xc4\x81\x08\x01\x00\x05\x01\x0b\x00\x06\xfd\x01\x00\x00\x00\x00\x00\x04\x00\x06\x80\x01\x09\x02\x34\x06\x80\x01\x09\x02\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00", 180)
        };
        for (std::size_t index = 0; index < fixtures.size(); ++index) {
            auto id = index < 2 ? MinecraftPacketIds::InventoryTransaction : MinecraftPacketIds::PlayerAuthInputPacket;
            std::string converted;
            if (index < 2) {
                if (packet_adapters::convertP1001InventoryTransactionBodyToP2225(fixtures[index], converted, resolvers)
                    != Status::Converted) { throw 0; }
            } else {
                std::string frame("\x90\x01", 2);
                frame.append(fixtures[index]);
                if (packet_adapters::convertP1001PlayerAuthInputToP2225(frame, converted, resolvers)
                    != packet_adapters::PlayerAuthInputConversionStatus::Converted) { throw 0; }
                converted.erase(0, 2);
            }
            auto decoded = MinecraftPackets::createPacket(id);
            if (!decoded) { throw 0; }
            ReadOnlyBinaryStream input(std::string_view(converted), false);
            if (!decoded->_read(input) || input.mHasOverflowed || input.mReadPointer != converted.size()) { throw 0; }
            BinaryStream written;
            decoded->write(written);
            if (written.mBuffer != converted) { throw 0; }
            if (index < 2) {
                std::string reply;
                if (packet_adapters::convertP2225InventoryTransactionToP1001(written.mBuffer, reply) != Status::Converted
                    || reply != fixtures[index]) { throw 0; }
            }
            mod.getLogger().info("MagicStar latest_transaction stage=native_use_verified sample={} bytes={} target_bytes={}",
                index, fixtures[index].size(), converted.size());
        }

        phase = "actor_interaction";
        std::array actorFixtures{
            std::string_view("\x00\x00\x01\x03\x01\x00\xc1\x02\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x80\x3f\x00\x00\x00\x40\x00\x00\x40\x40\x00\x00\x00\x3f\x00\x00\x80\x3e\x00\x00\x00\xbf", 42),
            std::string_view("\x00\x00\x01\x03\x01\x00\xc1\x02\x02\x10\x01\x00\x40\x00\x00\x01\x00\x0e\xa1\x9c\xc4\x81\x08\x0a\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x80\x3f\x00\x00\x00\x40\x00\x00\x40\x40\x00\x00\x00\x3f\x00\x00\x80\x3e\x00\x00\x00\xbf", 58)
        };
        for (std::size_t index = 0; index < actorFixtures.size(); ++index) {
            std::string converted;
            packet_adapters::P1001ActorInteraction observed;
            if (packet_adapters::convertP1001InventoryTransactionBodyToP2225(actorFixtures[index], converted, resolvers, &observed)
                != Status::Converted || observed.runtimeId != 321 || observed.action != static_cast<int>(index)) { throw 0; }
            auto decoded = MinecraftPackets::createPacket(MinecraftPacketIds::InventoryTransaction);
            if (!decoded) { throw 0; }
            ReadOnlyBinaryStream input(std::string_view(converted), false);
            if (!decoded->_read(input) || input.mHasOverflowed || input.mReadPointer != converted.size()) { throw 0; }
            auto const& payload = static_cast<InventoryTransactionPacket const&>(*decoded);
            if (payload.mVariantTransaction.get().index() != 3) { throw 0; }
            auto const& actor = std::get<ItemUseOnActorInventoryTransaction>(payload.mVariantTransaction.get());
            if (actor.mRuntimeId->rawID != 321 || static_cast<int>(actor.mActionType) != static_cast<int>(index)
                || static_cast<int>(actor.mHand) != 0 || actor.mSlot != (index == 0 ? 0 : 8)) { throw 0; }
            BinaryStream written;
            decoded->write(written);
            if (written.mBuffer != converted) { throw 0; }
            std::string reply;
            if (packet_adapters::convertP2225InventoryTransactionToP1001(written.mBuffer, reply) != Status::Converted
                || reply != actorFixtures[index]) { throw 0; }
            mod.getLogger().info("MagicStar latest_transaction stage=native_actor_verified action={} bytes={} target_bytes={}",
                index, actorFixtures[index].size(), converted.size());
        }

        phase = "release_and_auto";
        struct UsageFixture { MinecraftPacketIds id; std::string_view body; };
        std::array usageFixtures{
            UsageFixture{MinecraftPacketIds::InventoryTransaction, std::string_view("\x00\x00\x01\x04\x01\x00\x00\x00\x01\x00\x40\x00\x00\x01\x00\x0e\xa1\x9c\xc4\x81\x08\x0a\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x80\x3f\x00\x00\x00\x40\x00\x00\x40\x40", 44)},
            UsageFixture{MinecraftPacketIds::InventoryTransaction, std::string_view("\x00\x00\x01\x04\x01\x00\x02\x10\x01\x00\x40\x00\x00\x01\x00\x0e\xa1\x9c\xc4\x81\x08\x0a\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x80\x3f\x00\x00\x00\x40\x00\x00\x40\x40", 44)},
            UsageFixture{MinecraftPacketIds::ItemStackRequest, std::string_view("\x01\x05\x01\x0d\x11\x01\x01\x01\x01\x01\x00\x00\x00\x02\x00\x00\x00\x00\x00", 19)}
        };
        for (std::size_t index = 0; index < usageFixtures.size(); ++index) {
            auto const& fixture = usageFixtures[index];
            std::string target;
            bool converted = fixture.id == MinecraftPacketIds::InventoryTransaction
                ? packet_adapters::convertP1001InventoryTransactionBodyToP2225(fixture.body, target, resolvers) == Status::Converted
                : packet_adapters::convertP1001ItemStackRequestBodyToP2225(fixture.body, target, nullptr, native::ResolveNumericItem)
                    == packet_adapters::ItemStackRequestConversionStatus::Converted;
            if (!converted) { throw 0; }
            auto decoded = MinecraftPackets::createPacket(fixture.id);
            if (!decoded) { throw 0; }
            ReadOnlyBinaryStream input(std::string_view(target), false);
            if (!decoded->_read(input) || input.mHasOverflowed || input.mReadPointer != target.size()) { throw 0; }
            BinaryStream written;
            decoded->write(written);
            if (written.mBuffer != target) { throw 0; }
            if (fixture.id == MinecraftPacketIds::InventoryTransaction) {
                std::string reply;
                if (packet_adapters::convertP2225InventoryTransactionToP1001(written.mBuffer, reply) != Status::Converted
                    || reply != fixture.body) { throw 0; }
                auto const& payload = static_cast<InventoryTransactionPacket const&>(*decoded);
                if (payload.mVariantTransaction.get().index() != 4) { throw 0; }
                auto const& release = std::get<ItemReleaseInventoryTransaction>(payload.mVariantTransaction.get());
                if (static_cast<int>(release.mHand) != 0 || static_cast<int>(release.mActionType) != static_cast<int>(index)
                    || release.mSlot != (index == 0 ? 0 : 8)) { throw 0; }
            }
            mod.getLogger().info("MagicStar latest_usage stage=native_verified packet_id={} sample={} bytes={} target_bytes={}",
                static_cast<int>(fixture.id), index, fixture.body.size(), target.size());
        }

        phase = "sound";
        struct SoundFixture { MinecraftPacketIds id; std::string_view body; std::string_view legacy; };
        std::array soundFixtures{
            SoundFixture{MinecraftPacketIds::PlaySound, std::string_view("\x0a\x72\x65\x63\x6f\x72\x64\x2e\x63\x61\x74\x30\x80\x08\x4f\x00\x00\x80\x3f\x00\x00\x80\x3f\x01\x01\x01\x45\x01\x00\x00\x00\x00\x00\x00\x01\x00\x00\x00\x00", 39), std::string_view("\x0a\x72\x65\x63\x6f\x72\x64\x2e\x63\x61\x74\x30\x80\x08\x4f\x00\x00\x80\x3f\x00\x00\x80\x3f\x01\x45\x01\x00\x00\x00\x00\x00\x00", 32)},
            SoundFixture{MinecraftPacketIds::ClientboundUpdateSoundData, std::string_view("\x45\x01\x00\x00\x00\x00\x00\x00\x00\x00", 10), std::string_view("\x45\x01\x00\x00\x00\x00\x00\x00\x04\x53\x74\x6f\x70", 13)},
            SoundFixture{MinecraftPacketIds::RecordStarted, std::string_view("\x06\x80\x01\x09\x45\x01\x00\x00\x00\x00\x00\x00", 12), std::string_view("", 0)},
            SoundFixture{MinecraftPacketIds::ClientboundUpdateSoundData, std::string_view("\x45\x01\x00\x00\x00\x00\x00\x00\x03\x03\x00\x00\x00\x40\x00\x00\x00\x00", 18), std::string_view("", 0)}
        };
        for (auto const& fixture : soundFixtures) {
            auto decoded = MinecraftPackets::createPacket(fixture.id);
            if (!decoded) { throw 0; }
            ReadOnlyBinaryStream input(fixture.body, false);
            if (!decoded->_read(input) || input.mHasOverflowed || input.mReadPointer != fixture.body.size()) { throw 0; }
            BinaryStream written;
            decoded->write(written);
            if (written.mBuffer != fixture.body) { throw 0; }
            std::string target;
            auto status = fixture.id == MinecraftPacketIds::PlaySound
                ? packet_adapters::convertP2225PlaySoundToP1001(fixture.body, target)
                : fixture.id == MinecraftPacketIds::ClientboundUpdateSoundData
                    ? packet_adapters::convertP2225SoundUpdateToP1001(fixture.body, target)
                    : packet_adapters::validateP2225RecordStartedForP1001(fixture.body);
            if (fixture.legacy.empty()) {
                if (status != packet_adapters::SoundConversionStatus::Omitted || !target.empty()) { throw 0; }
            } else if (status != packet_adapters::SoundConversionStatus::Converted || target != fixture.legacy) { throw 0; }
            mod.getLogger().info("MagicStar latest_sound stage=native_verified packet_id={} status={} bytes={} target_bytes={}",
                static_cast<int>(fixture.id), static_cast<int>(status), fixture.body.size(), target.size());
        }

        phase = "held_equipment";
        std::string equipment("\x1f", 1);
        equipment.append("\x11\x01\x00\x40\x00\x00\x01\x00\x0e\xa1\x9c\xc4\x81\x08\x0a\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00", 28);
        std::string equipped;
        if (packet_adapters::convertP1001MobEquipmentFrameToP2225(equipment, equipped, resolvers) != Status::Converted) { throw 0; }
        auto equipmentNative = MinecraftPackets::createPacket(MinecraftPacketIds::PlayerEquipment);
        if (!equipmentNative) { throw 0; }
        ReadOnlyBinaryStream equipmentInput(std::string_view(equipped).substr(1), false);
        if (!equipmentNative->_read(equipmentInput) || equipmentInput.mHasOverflowed
            || equipmentInput.mReadPointer != equipped.size() - 1) { throw 0; }
        BinaryStream equipmentWritten;
        equipmentNative->write(equipmentWritten);
        std::string equipmentOld;
        if (equipmentWritten.mBuffer != std::string_view(equipped).substr(1)
            || packet_adapters::convertP2225MobEquipmentToP1001(equipmentWritten.mBuffer, equipmentOld) != Status::Converted
            || equipmentOld != std::string_view(equipment).substr(1)) { throw 0; }
        mod.getLogger().info("MagicStar latest_transaction stage=native_equipment_verified bytes={} target_bytes={}",
            equipment.size(), equipped.size());

        phase = "animate";
        std::array animations{
            std::string_view("\x01\xc5\x02\x00\x00\x00\x00\x00", 8),
            std::string_view("\x01\xc5\x02\x00\x00\x00\x00\x01\x05\x62\x75\x69\x6c\x64", 14),
            std::string_view("\x01\xc5\x02\x00\x00\x00\x00\x01\x04\x6d\x69\x6e\x65", 13)
        };
        for (auto old : animations) {
            std::string frame(1, '\x2c');
            frame.append(old);
            std::string target;
            if (packet_adapters::convertP1001AnimateFrameToP2225(frame, target)
                != packet_adapters::AnimateConversionStatus::Converted) { throw 0; }
            if (target.size() != frame.size() + 1 || target.back() != '\0') { throw 0; }
            for (const char hand : {'\0', '\1'}) {
                target.back() = hand;
                auto decoded = MinecraftPackets::createPacket(MinecraftPacketIds::Animate);
                if (!decoded) { throw 0; }
                ReadOnlyBinaryStream input(std::string_view(target).substr(1), false);
                if (!decoded->_read(input) || input.mHasOverflowed || input.mReadPointer != target.size() - 1) { throw 0; }
                BinaryStream written;
                decoded->write(written);
                std::string legacy;
                if (written.mBuffer != std::string_view(target).substr(1)
                    || packet_adapters::ProjectP2225LegacyAnimate(written.mBuffer, legacy)
                        != packet_adapters::AnimateConversionStatus::Converted || legacy != old) { throw 0; }
            }
        }
        mod.getLogger().info("MagicStar latest_animate stage=native_verified samples=6");

        phase = "anvil_damage";
        static_assert(static_cast<int>(MinecraftPacketIds::AnvilDamage) == 141);
        std::array anvilFrames{
            std::string_view("\x8d\x01\x00\x00\x00\x00", 6),
            std::string_view("\x8d\x01\x01\x1e\x80\x01\x21", 7),
            std::string_view("\x8d\x79\xff\x01\x7f\xfe\x01", 7)
        };
        for (auto frame : anvilFrames) {
            phase = "anvil_convert";
            bytes = frame.size();
            std::string target;
            if (packet_adapters::convertP1001AnvilDamageFrameToP2225(frame, target)
                != packet_adapters::AnvilDamageConversionStatus::Converted
                || target.substr(0, 2) != frame.substr(0, 2) || target.substr(2) != frame.substr(3)) { throw 0; }
            targetBytes = target.size();
            phase = "anvil_factory";
            auto decoded = MinecraftPackets::createPacket(MinecraftPacketIds::AnvilDamage);
            if (!decoded) { throw 0; }
            phase = "anvil_read";
            ReadOnlyBinaryStream input(std::string_view(target).substr(2), false);
            if (!decoded->_read(input) || input.mHasOverflowed || input.mReadPointer != target.size() - 2) { throw 0; }
            BinaryStream written;
            decoded->write(written);
            phase = "anvil_write";
            if (written.mBuffer != std::string_view(target).substr(2)) { throw 0; }
            phase = "anvil_legacy_control";
            if (frame == anvilFrames.front()) {
                auto unconverted = MinecraftPackets::createPacket(MinecraftPacketIds::AnvilDamage);
                if (!unconverted) { throw 0; }
                ReadOnlyBinaryStream legacy(frame.substr(2), false);
                if (unconverted->_read(legacy) && !legacy.mHasOverflowed
                    && legacy.mReadPointer == frame.size() - 2) { throw 0; }
            }
        }
        mod.getLogger().info("MagicStar latest_anvil stage=native_verified samples=3");

        return true;
    } catch (...) {}
    mod.getLogger().warn(
        "MagicStar latest_transaction stage=native_rejected phase={} bytes={} target_bytes={}",
        phase, bytes, targetBytes);
    return false;
}

#if MAGICSTAR_MANAGED_RAKNET_LAB
static bool validateLegacyPredictionDefaults() {
    try {
        constexpr auto id = MinecraftPacketIds::ClientMovementPredictionSyncPacket;
        static_assert(static_cast<int>(id) == 322);
        auto packet = MinecraftPackets::createPacket(id);
        if (!packet || packet->getId() != id) return false;
        auto& report = static_cast<ClientMovementPredictionSyncPacket&>(*packet);
        if (report.mIsFlying) return false;
        report.mActorDataFlag.get().mValue = {};
        report.mActorBoundingBox.get().mValue = {1, 2, 3};
        auto& attrs = report.mMovementAttributes.get();
        attrs.mMovementSpeed.get() = 4;
        attrs.mUnderwaterMovementSpeed.get() = 5;
        attrs.mLavaMovementSpeed.get() = 6;
        attrs.mJumpStrength.get() = 7;
        attrs.mHealth.get() = 8;
        attrs.mHunger.get() = 9;
        attrs.mFrictionModifier.get().reset();
        attrs.mBounciness.get().reset();
        attrs.mAirDragModifier.get().reset();
        report.mActorID.get().rawID = -7;
        for (const int protocol : {776, 819}) {
            report.mIsFlying = protocol != 776;
            BinaryStream body;
            packet->write(body);
            if (body.mBuffer.size() != 51) return false;
            auto old = body.mBuffer;
            old.erase(37, 12);
            if (protocol == 776) old.pop_back();
            std::string projected;
            if (!packet_adapters::ConvertLegacyPredictionToP2225(protocol, old, projected) ||
                projected != body.mBuffer || !packet_adapters::ValidateP2225MovementPredictionSyncBody<130>(projected))
                return false;
            auto reconstructed = MinecraftPackets::createPacket(id);
            ReadOnlyBinaryStream in(std::string_view(projected), false);
            if (!reconstructed || reconstructed->getId() != id || !reconstructed->_read(in) ||
                in.mHasOverflowed || in.mReadPointer != projected.size()) return false;
            const auto& decoded = static_cast<const ClientMovementPredictionSyncPacket&>(*reconstructed);
            const auto& physics = decoded.mMovementAttributes.get();
            if (decoded.mActorID.get().rawID != -7 || decoded.mIsFlying != report.mIsFlying ||
                physics.mFrictionModifier.get() != 1.f || physics.mBounciness.get() != 0.f ||
                physics.mAirDragModifier.get() != 1.f) return false;
        }
        return true;
    } catch (...) { return false; }
}
#endif

bool validateLatestPlayerMovementAbi(ll::mod::NativeMod& mod) {
#if MAGICSTAR_MANAGED_RAKNET_LAB
    if (!validateLegacyPredictionDefaults()) {
        mod.getLogger().warn("MagicStar legacy_prediction stage=native_defaults_rejected");
        return false;
    }
    mod.getLogger().info("MagicStar legacy_prediction stage=native_defaults_verified");
#endif
    static_assert(static_cast<int>(MinecraftPacketIds::MovePlayer) == 19);
    static_assert(static_cast<int>(PlayerPositionModeComponent::PositionMode::Normal) == 0);
    static_assert(static_cast<int>(PlayerPositionModeComponent::PositionMode::Respawn) == 1);
    static_assert(static_cast<int>(PlayerPositionModeComponent::PositionMode::Teleport) == 2);
    static_assert(static_cast<int>(PlayerPositionModeComponent::PositionMode::OnlyHeadRot) == 3);
    std::size_t bodySize = 0;
    std::size_t targetSize = 0;
    auto status = packet_adapters::PlayerMovementConversionStatus::Malformed;
    char const* phase = "factory";
    auto rejected = [&] {
        mod.getLogger().warn("MagicStar latest_move_player stage=native_factory_rejected phase={} status={} bytes={} target_bytes={}",
            phase, static_cast<int>(status), bodySize, targetSize);
        return false;
    };
    try {
        auto native = MinecraftPackets::createPacket(MinecraftPacketIds::MovePlayer);
        if (!native || native->getId() != MinecraftPacketIds::MovePlayer) { return rejected(); }
        phase = "write";
        BinaryStream body;
        native->write(body);
        bodySize = body.mBuffer.size();
        phase = "read_factory";
        auto decoded = MinecraftPackets::createPacket(MinecraftPacketIds::MovePlayer);
        if (!decoded || decoded->getId() != MinecraftPacketIds::MovePlayer) { return rejected(); }
        phase = "read";
        ReadOnlyBinaryStream input(std::string_view(body.mBuffer), false);
        if (!decoded->_read(input) || input.mHasOverflowed || input.mReadPointer != bodySize) { return rejected(); }
        phase = "roundtrip";
        BinaryStream roundtrip;
        decoded->write(roundtrip);
        if (roundtrip.mBuffer != body.mBuffer) { return rejected(); }
        phase = "conversion";
        std::string legacy;
        status = packet_adapters::convertP2225MovePlayerToP1001(body.mBuffer, legacy);
        targetSize = legacy.size();
        if (status != packet_adapters::PlayerMovementConversionStatus::Converted) { return rejected(); }
        phase = "layout";
        auto layout = packet_adapters::validateP2225MovePlayerBody(body.mBuffer);
        auto const& originalPayload = static_cast<MovePlayerPacket const&>(*native);
        auto const& decodedPayload = static_cast<MovePlayerPacket const&>(*decoded);
        if (!layout || targetSize + 1 != bodySize
            || layout->mode != static_cast<std::uint8_t>(originalPayload.mResetPosition)
            || layout->mode != static_cast<std::uint8_t>(decodedPayload.mResetPosition)
            || layout->hasTeleport != originalPayload.mTeleportData.get().has_value()
            || layout->hasTeleport != decodedPayload.mTeleportData.get().has_value()) { return rejected(); }
        phase = "reverse_conversion";
        std::string restored;
        status = packet_adapters::convertP1001MovePlayerBodyToP2225(legacy, restored);
        if (status != packet_adapters::PlayerMovementConversionStatus::Converted || restored != body.mBuffer) {
            return rejected();
        }
        mod.getLogger().info("MagicStar latest_move_player stage=native_factory_verified bytes={} target_bytes={} mode={}",
            bodySize, targetSize, static_cast<unsigned>(layout->mode));
        static_assert(static_cast<int>(MinecraftPacketIds::MoveDeltaActor) == 111);
        phase = "delta_native_roundtrip";
        auto verifyDelta = [&](std::string const& fixture, std::string const& expected) {
            auto delta = MinecraftPackets::createPacket(MinecraftPacketIds::MoveDeltaActor);
            if (!delta || delta->getId() != MinecraftPacketIds::MoveDeltaActor) { return false; }
            ReadOnlyBinaryStream seeded(std::string_view(fixture), false);
            if (!delta->_read(seeded) || seeded.mHasOverflowed || seeded.mReadPointer != fixture.size()) { return false; }
            BinaryStream written;
            delta->write(written);
            if (written.mBuffer != fixture) { return false; }
            auto reread = MinecraftPackets::createPacket(MinecraftPacketIds::MoveDeltaActor);
            if (!reread) { return false; }
            ReadOnlyBinaryStream inputAgain(std::string_view(written.mBuffer), false);
            if (!reread->_read(inputAgain) || inputAgain.mHasOverflowed
                || inputAgain.mReadPointer != fixture.size()) { return false; }
            BinaryStream rewritten;
            reread->write(rewritten);
            if (rewritten.mBuffer != fixture) { return false; }
            std::string target;
            return packet_adapters::convertP2225MoveActorDeltaToP1001(written.mBuffer, target)
                == packet_adapters::PlayerMovementConversionStatus::Converted && target == expected;
        };
        std::string emptyDelta(12, '\0');
        emptyDelta[0] = 1;
        if (!verifyDelta(emptyDelta, std::string("\x01\x00\x00", 3))) { return rejected(); }
        std::string headDelta = emptyDelta;
        headDelta[6] = 1;
        headDelta.insert(7, 1, '@');
        headDelta[8] = 1;
        headDelta.back() = 3;
        if (!verifyDelta(headDelta, std::string("\x01\x60\x00\x40", 4))) { return rejected(); }
        std::string fullDelta(1, '\x01');
        std::string expectedDelta("\x01\xff\x01", 3);
        for (unsigned field = 0; field < 6; ++field) {
            fullDelta.push_back(1);
            auto value = field < 3 ? std::string("\x00\x00\x80\x3f", 4) : std::string(1, '@');
            fullDelta.append(value);
            expectedDelta.append(value);
        }
        fullDelta.append("\x01\x01\x01\x00\x03", 5);
        if (!verifyDelta(fullDelta, expectedDelta)) { return rejected(); }
        fullDelta[fullDelta.size() - 2] = 1;
        if (!verifyDelta(fullDelta, expectedDelta)) { return rejected(); }
        headDelta[headDelta.size() - 2] = 1;
        if (!verifyDelta(headDelta, std::string("\x01\x60\x00\x40", 4))) { return rejected(); }
        fullDelta[fullDelta.size() - 2] = 2;
        std::string unchanged = "unchanged";
        if (packet_adapters::convertP2225MoveActorDeltaToP1001(fullDelta, unchanged)
                != packet_adapters::PlayerMovementConversionStatus::Malformed || unchanged != "unchanged") {
            return rejected();
        }
        mod.getLogger().info("MagicStar latest_move_delta stage=native_factory_verified fixtures=5");
        return true;
    } catch (...) { return rejected(); }
}

bool validateLatestPlayerListAbi(ll::mod::NativeMod& mod) {
    using Status = packet_adapters::PlayerListConversionStatus;
    using AddEntry = PlayerListPacketPayload::AddEntry;
    using RemoveEntry = PlayerListPacketPayload::RemoveEntry;
    static_assert(static_cast<int>(MinecraftPacketIds::PlayerList) == 63);
    std::size_t bodySize = 0;
    std::size_t targetSize = 0;
    auto status = Status::Malformed;
    char const* phase = "factory";
    auto rejected = [&] {
        mod.getLogger().warn(
            "MagicStar latest_player_list stage=native_factory_rejected phase={} status={} bytes={} target_bytes={}",
            phase, static_cast<int>(status), bodySize, targetSize);
        return false;
    };
    try {
        auto native = MinecraftPackets::createPacket(MinecraftPacketIds::PlayerList);
        if (!native || native->getId() != MinecraftPacketIds::PlayerList) { return rejected(); }
        auto& entries = static_cast<PlayerListPacket&>(*native).mEntries.get();
        auto verify = [&](std::span<std::uint8_t const> actions) {
            phase = "write";
            BinaryStream body;
            native->write(body);
            bodySize = body.mBuffer.size();
            phase = "read_factory";
            auto decoded = MinecraftPackets::createPacket(MinecraftPacketIds::PlayerList);
            if (!decoded || decoded->getId() != MinecraftPacketIds::PlayerList) { return false; }
            phase = "read";
            ReadOnlyBinaryStream input(std::string_view(body.mBuffer), false);
            if (!decoded->_read(input) || input.mHasOverflowed || input.mReadPointer != bodySize) { return false; }
            phase = "roundtrip";
            BinaryStream roundtrip;
            decoded->write(roundtrip);
            if (roundtrip.mBuffer != body.mBuffer) { return false; }
            phase = "conversion";
            std::vector<std::string> legacy;
            status = packet_adapters::convertP2225PlayerListToP1001(body.mBuffer, legacy);
            targetSize = 0;
            for (auto const& run : legacy) { targetSize += run.size(); }
            if (status != Status::Converted || legacy.size() != actions.size()) { return false; }
            phase = "layout";
            if (entries.empty()) { return legacy.size() == 1 && legacy.front() == std::string(2, '\0'); }
            // Read the actual native trust text; the guard never assigns trust or creates player identities.
            packet_adapters::detail::P2225RosterCursor source(body.mBuffer);
            if (source.var32() != entries.size()) { return false; }
            for (std::size_t i = 0; i < actions.size(); ++i) {
                auto variant = source.var32();
                auto action = source.byte();
                if (action != actions[i] || variant != (action == 0 ? 1U : 0U)) { return false; }
                (void)source.take(16);
                bool trusted = false;
                if (action == 0) {
                    (void)source.var<std::uint64_t>();
                    (void)source.slice();
                    (void)source.slice();
                    auto playFab = source.slice();
                    (void)source.slice();
                    (void)source.take(4);
                    packet_adapters::detail::P2225RosterBudget allowance{0};
                    packet_adapters::detail::P2225RosterWriter skin(allowance);
                    bool unsupported = false;
                    if (!packet_adapters::detail::copyP2225RosterSkin(source, skin, playFab, trusted, unsupported)
                        || unsupported || allowance.exceeded) { return false; }
                    for (unsigned b = 0; b < 3; ++b) { (void)source.boolean(); }
                    (void)source.take(4);
                }
                std::size_t offset = 1;
                auto count = packet_adapters::wire::readVarUInt<std::uint32_t>(legacy[i], offset);
                if (legacy[i].empty() || static_cast<std::uint8_t>(legacy[i][0]) != action || !count || *count != 1
                    || (action == 0 && (legacy[i].size() <= 2
                        || static_cast<std::uint8_t>(legacy[i].back()) != static_cast<unsigned>(trusted)))) { return false; }
            }
            return source.finished();
        };
        constexpr std::array<std::uint8_t, 1> add{0};
        if (!entries.empty() || !verify(add)) { return rejected(); }
        mod.getLogger().info(
            "MagicStar latest_player_list stage=native_factory_verified entries=0 groups=1 bytes={} target_bytes={}",
            bodySize, targetSize);
        PlayerListEntry entry;
        entry.mSkin = SerializedSkinRef::createTrustedDefaultSerializedSkin();
        auto factorySkinValid = entry.mSkin.get().isValid();
        entries.emplace_back(std::in_place_type<AddEntry>, entry);
        std::get<AddEntry>(entries.back()).mPlayFabId = entry.mPlayFabId;
        if (!verify(add)) { return rejected(); }
        mod.getLogger().info(
            "MagicStar latest_player_list stage=native_skin_verified entries=1 groups=1 bytes={} target_bytes={} skin_valid={}",
            bodySize, targetSize, factorySkinValid);
        RemoveEntry remove;
        remove.mAction = PlayerListPacketType::Remove;
        remove.mUUID = entry.mUUID;
        entries.emplace_back(std::in_place_type<RemoveEntry>, remove);
        entries.emplace_back(std::in_place_type<AddEntry>, entry);
        std::get<AddEntry>(entries.back()).mPlayFabId = entry.mPlayFabId;
        constexpr std::array<std::uint8_t, 3> mixed{0, 1, 0};
        if (!verify(mixed)) { return rejected(); }
        mod.getLogger().info(
            "MagicStar latest_player_list stage=native_mixed_verified entries=3 groups=3 bytes={} target_bytes={}",
            bodySize, targetSize);
        return true;
    } catch (...) { return rejected(); }
}

} // namespace

bool probeP2225ToP2168StartGame(ll::mod::NativeMod& mod) {
    using Status = packet_adapters::StartGameConversionStatus;
    using namespace std::string_view_literals;
    struct Fixture { std::string_view nativeBody; std::string_view targetBody; Status expected; };
    // Independent fixed SDK writers: b36ddade9b46/2168 and312cf3a12c0e/2225.
    // Populated rules/NBT/definitions and all join sections distinguish these
    // controls from empty defaults; the final cases verify native-only refusal.
    static constexpr std::array<Fixture, 5> fixtures{{
        {
            "\201\200\001\200\200\200\200\200\040\002\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\000\002\002\000\004\000\000\000\001\000\000\000\000\001\000\000\000\000\000\000\000\000\000"
            "\000\000\000\001\001\000\000\001\000\003\006\162\165\154\145\055\142\000\001\001\006\162\165\154\145\055\151\000\002\200\000\000"
            "\000\006\162\165\154\145\055\146\000\003\000\000\000\077\000\000\000\000\000\000\000\002\000\000\000\000\000\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\007\146\151\170\164\165\162\145\011\160\062"
            "\061\066\070\055\141\142\151\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\001\007\061\056\062\066\056\066\060\012"
            "\000\012\006\156\145\163\164\145\144\003\005\166\141\154\165\145\042\000\000\360\336\274\232\170\126\064\022\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\000\000\000\001\000\000\001\163\001\143\001\167\001\157"sv,
            "\201\200\001\200\200\200\200\200\040\002\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\000\002\002\000\004\000\000\000\001\000\000\000\001\000\000\000\000\000\000\000\000\000\000"
            "\000\000\001\001\000\000\001\000\003\006\162\165\154\145\055\142\000\001\001\006\162\165\154\145\055\151\000\002\200\000\000\000"
            "\006\162\165\154\145\055\146\000\003\000\000\000\077\000\000\000\000\000\000\000\002\000\000\000\000\000\000\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\007\146\151\170\164\165\162\145\011\160\062\061"
            "\066\070\055\141\142\151\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\001\007\061\056\062\066\056\066\060\012\000"
            "\012\006\156\145\163\164\145\144\003\005\166\141\154\165\145\042\000\000\360\336\274\232\170\126\064\022\000\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\000\000\001\000\000\001\163\001\143\001\167\001\157"sv,
            Status::Converted},
        {
            "\201\200\001\200\200\200\200\200\040\002\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\000\002\002\000\004\000\000\000\001\000\000\000\000\001\000\000\000\000\000\000\000\000\000"
            "\000\000\000\001\001\000\000\001\000\003\006\162\165\154\145\055\142\000\001\001\006\162\165\154\145\055\151\000\002\200\000\000"
            "\000\006\162\165\154\145\055\146\000\003\000\000\000\077\000\000\000\000\000\000\000\002\000\000\000\000\000\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\007\146\151\170\164\165\162\145\011\160\062"
            "\061\066\070\055\141\142\151\000\000\000\000\000\000\000\000\000\000\000\000\000\001\014\143\165\163\164\157\155\072\142\154\157"
            "\143\153\012\000\012\006\163\164\141\164\145\163\003\003\153\145\171\016\000\000\000\001\007\061\056\062\066\056\066\060\012\000"
            "\012\006\156\145\163\164\145\144\003\005\166\141\154\165\145\042\000\000\360\336\274\232\170\126\064\022\000\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\000\001\001\000\001\001\357\315\253\211\147\105\043\001\357\315\253\211\147\105\043\001\012"
            "\145\170\160\145\162\151\145\156\143\145\000\001\005\167\157\162\154\144\007\143\162\145\141\164\157\162\000\001\010\163\143\145"
            "\156\141\162\151\157\000\001\005\163\164\157\162\145\004\156\141\155\145\000\001\163\001\143\001\167\001\157"sv,
            "\201\200\001\200\200\200\200\200\040\002\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\000\002\002\000\004\000\000\000\001\000\000\000\001\000\000\000\000\000\000\000\000\000\000"
            "\000\000\001\001\000\000\001\000\003\006\162\165\154\145\055\142\000\001\001\006\162\165\154\145\055\151\000\002\200\000\000\000"
            "\006\162\165\154\145\055\146\000\003\000\000\000\077\000\000\000\000\000\000\000\002\000\000\000\000\000\000\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\007\146\151\170\164\165\162\145\011\160\062\061"
            "\066\070\055\141\142\151\000\000\000\000\000\000\000\000\000\000\000\000\000\001\014\143\165\163\164\157\155\072\142\154\157\143"
            "\153\012\000\012\006\163\164\141\164\145\163\003\003\153\145\171\016\000\000\000\001\007\061\056\062\066\056\066\060\012\000\012"
            "\006\156\145\163\164\145\144\003\005\166\141\154\165\145\042\000\000\360\336\274\232\170\126\064\022\000\000\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\001\001\000\001\001\357\315\253\211\147\105\043\001\357\315\253\211\147\105\043\001\012\145"
            "\170\160\145\162\151\145\156\143\145\000\001\005\167\157\162\154\144\007\143\162\145\141\164\157\162\000\001\010\163\143\145\156"
            "\141\162\151\157\000\001\005\163\164\157\162\145\004\156\141\155\145\000\001\163\001\143\001\167\001\157"sv,
            Status::Converted},
        {
            "\201\200\001\200\200\200\200\200\040\002\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\000\002\002\000\004\000\000\000\001\000\000\000\000\001\000\000\000\000\000\000\000\000\000"
            "\000\000\000\001\001\000\000\001\000\003\006\162\165\154\145\055\142\000\001\001\006\162\165\154\145\055\151\000\002\200\000\000"
            "\000\006\162\165\154\145\055\146\000\003\000\000\000\077\000\000\000\000\000\000\000\002\000\000\000\000\000\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\007\146\151\170\164\165\162\145\011\160\062"
            "\061\066\070\055\141\142\151\000\000\000\000\000\000\000\000\000\000\000\000\000\001\014\143\165\163\164\157\155\072\142\154\157"
            "\143\153\012\000\012\006\163\164\141\164\145\163\003\003\153\145\171\016\000\000\000\001\007\061\056\062\066\056\066\060\012\000"
            "\012\006\156\145\163\164\145\144\003\005\166\141\154\165\145\042\000\000\360\336\274\232\170\126\064\022\000\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\000\000\001\000\001\001\357\315\253\211\147\105\043\001\357\315\253\211\147\105\043\001\012"
            "\145\170\160\145\162\151\145\156\143\145\000\001\005\167\157\162\154\144\007\143\162\145\141\164\157\162\000\001\010\163\143\145"
            "\156\141\162\151\157\000\001\005\163\164\157\162\145\004\156\141\155\145\001\001\004\162\151\143\150\001\163\001\143\001\167\001"
            "\157"sv,
            "\201\200\001\200\200\200\200\200\040\002\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\000\002\002\000\004\000\000\000\001\000\000\000\001\000\000\000\000\000\000\000\000\000\000"
            "\000\000\001\001\000\000\001\000\003\006\162\165\154\145\055\142\000\001\001\006\162\165\154\145\055\151\000\002\200\000\000\000"
            "\006\162\165\154\145\055\146\000\003\000\000\000\077\000\000\000\000\000\000\000\002\000\000\000\000\000\000\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\007\146\151\170\164\165\162\145\011\160\062\061"
            "\066\070\055\141\142\151\000\000\000\000\000\000\000\000\000\000\000\000\000\001\014\143\165\163\164\157\155\072\142\154\157\143"
            "\153\012\000\012\006\163\164\141\164\145\163\003\003\153\145\171\016\000\000\000\001\007\061\056\062\066\056\066\060\012\000\012"
            "\006\156\145\163\164\145\144\003\005\166\141\154\165\145\042\000\000\360\336\274\232\170\126\064\022\000\000\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\000\001\000\001\001\357\315\253\211\147\105\043\001\357\315\253\211\147\105\043\001\012\145"
            "\170\160\145\162\151\145\156\143\145\000\001\005\167\157\162\154\144\007\143\162\145\141\164\157\162\000\001\010\163\143\145\156"
            "\141\162\151\157\000\001\005\163\164\157\162\145\004\156\141\155\145\001\000\000\004\162\151\143\150\001\163\001\143\001\167\001"
            "\157"sv,
            Status::Converted},
        {
            "\201\200\001\200\200\200\200\200\040\002\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\000\002\002\000\004\000\000\000\001\000\000\000\001\001\000\000\000\000\000\000\000\000\000"
            "\000\000\000\001\001\000\000\001\000\003\006\162\165\154\145\055\142\000\001\001\006\162\165\154\145\055\151\000\002\200\000\000"
            "\000\006\162\165\154\145\055\146\000\003\000\000\000\077\000\000\000\000\000\000\000\002\000\000\000\000\000\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\007\146\151\170\164\165\162\145\011\160\062"
            "\061\066\070\055\141\142\151\000\000\000\000\000\000\000\000\000\000\000\000\000\001\014\143\165\163\164\157\155\072\142\154\157"
            "\143\153\012\000\012\006\163\164\141\164\145\163\003\003\153\145\171\016\000\000\000\001\007\061\056\062\066\056\066\060\012\000"
            "\012\006\156\145\163\164\145\144\003\005\166\141\154\165\145\042\000\000\360\336\274\232\170\126\064\022\000\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\000\001\001\000\001\001\357\315\253\211\147\105\043\001\357\315\253\211\147\105\043\001\012"
            "\145\170\160\145\162\151\145\156\143\145\000\001\005\167\157\162\154\144\007\143\162\145\141\164\157\162\000\001\010\163\143\145"
            "\156\141\162\151\157\000\001\005\163\164\157\162\145\004\156\141\155\145\001\001\004\162\151\143\150\001\163\001\143\001\167\001"
            "\157"sv,
            ""sv,
            Status::UnsupportedWorld},
        {
            "\201\200\001\200\200\200\200\200\040\002\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\000\002\002\000\004\000\000\000\001\000\000\000\000\001\000\000\000\000\000\000\000\000\000"
            "\000\000\000\001\001\000\000\001\000\003\006\162\165\154\145\055\142\000\001\001\006\162\165\154\145\055\151\000\002\200\000\000"
            "\000\006\162\165\154\145\055\146\000\003\000\000\000\077\000\000\000\000\000\000\000\002\000\000\000\000\000\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\007\146\151\170\164\165\162\145\011\160\062"
            "\061\066\070\055\141\142\151\000\000\000\000\000\000\000\000\000\000\000\000\000\001\014\143\165\163\164\157\155\072\142\154\157"
            "\143\153\012\000\012\006\163\164\141\164\145\163\003\003\153\145\171\016\000\000\000\001\007\061\056\062\066\056\066\060\012\000"
            "\012\006\156\145\163\164\145\144\003\005\166\141\154\165\145\042\000\000\360\336\274\232\170\126\064\022\000\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\000\000\001\000\001\001\357\315\253\211\147\105\043\001\357\315\253\211\147\105\043\001\012"
            "\145\170\160\145\162\151\145\156\143\145\000\001\005\167\157\162\154\144\007\143\162\145\141\164\157\162\000\001\010\163\143\145"
            "\156\141\162\151\157\000\001\005\163\164\157\162\145\004\156\141\155\145\001\000\001\163\001\143\001\167\001\157"sv,
            ""sv,
            Status::UnsupportedWorld},
    }};
    std::size_t fixtureIndex = 0;
    std::string_view phase = "factory";
    std::size_t consumed = 0;
    std::size_t sourceBytes = 0;
    std::size_t encodedBytes = 0;
    std::size_t mismatch = 0;
    auto rejected = [&] {
        mod.getLogger().warn(
            "MagicStar p2168_start_game stage=native_codec_rejected fixture={} phase={} consumed={} source_bytes={} encoded_bytes={} mismatch={} route_enabled=0",
            fixtureIndex, phase, consumed, sourceBytes, encodedBytes, mismatch);
        return false;
    };
    try {
        for (auto const& fixture : fixtures) {
            sourceBytes = fixture.nativeBody.size();
            phase = "reference";
            std::string reference = "preserved";
            if (packet_adapters::convertP2225StartGameToP2168(fixture.nativeBody, reference) != fixture.expected
                || reference != (fixture.expected == Status::Converted
                    ? fixture.targetBody : std::string_view{"preserved"})) { return rejected(); }
            phase = "factory";
            auto native = MinecraftPackets::createPacket(MinecraftPacketIds::StartGame);
            if (!native) { return rejected(); }
            phase = "read";
            ReadOnlyBinaryStream input(fixture.nativeBody, false);
            auto read = native->_read(input);
            consumed = input.mReadPointer;
            if (!read || input.mHasOverflowed
                || input.mReadPointer != fixture.nativeBody.size()) { return rejected(); }
            phase = "rewrite";
            BinaryStream encoded;
            native->write(encoded);
            encodedBytes = encoded.mBuffer.size();
            mismatch = 0;
            while (mismatch < encodedBytes && mismatch < sourceBytes
                   && encoded.mBuffer[mismatch] == fixture.nativeBody[mismatch]) { ++mismatch; }
            // BDS expands a partial gamerule list to its registered defaults.
            // Require stability of its canonical body rather than the sparse seed.
            auto roundtrip = MinecraftPackets::createPacket(MinecraftPacketIds::StartGame);
            ReadOnlyBinaryStream canonicalInput(std::string_view(encoded.mBuffer), false);
            if (!roundtrip || !roundtrip->_read(canonicalInput) || canonicalInput.mHasOverflowed
                || canonicalInput.mReadPointer != encodedBytes) { return rejected(); }
            BinaryStream reencoded;
            roundtrip->write(reencoded);
            if (reencoded.mBuffer != encoded.mBuffer) { return rejected(); }
            phase = "conversion";
            std::string converted = "preserved";
            auto status = packet_adapters::convertP2225StartGameToP2168(encoded.mBuffer, converted);
            if (status != fixture.expected || (status != Status::Converted && converted != "preserved")) {
                return rejected();
            }
            if (status == Status::Converted) {
                phase = "wrapper";
                packet_adapters::P1001BodyPacket wrapped(*native, converted);
                BinaryStream body;
                wrapped.write(body);
                if (body.mBuffer != converted || wrapped.getId() != native->getId()
                    || wrapped.mPriority != native->mPriority || wrapped.mReliability != native->mReliability
                    || wrapped.mSenderSubId != native->mSenderSubId || wrapped.mHandler != native->mHandler
                    || wrapped.mIsHandled != native->mIsHandled || wrapped.mReceiveTimepoint != native->mReceiveTimepoint
                    || wrapped.mCompressible != native->mCompressible) { return rejected(); }
                phase = "fixture_export";
                // Only fixed synthetic factory objects reach this explicit isolated
                // diagnostic. Export them for the independent target SDK reader.
                auto directory = mod.getDataDir() / "p2168-startgame-codec";
                std::filesystem::create_directories(directory);
                std::ofstream nativeFile(directory / (std::to_string(fixtureIndex) + ".native.bin"), std::ios::binary);
                std::ofstream targetFile(directory / (std::to_string(fixtureIndex) + ".target.bin"), std::ios::binary);
                nativeFile.write(encoded.mBuffer.data(), static_cast<std::streamsize>(encoded.mBuffer.size()));
                targetFile.write(converted.data(), static_cast<std::streamsize>(converted.size()));
                nativeFile.close();
                targetFile.close();
                if (!nativeFile || !targetFile) { return rejected(); }
            }
            ++fixtureIndex;
        }
        mod.getLogger().info(
            "MagicStar p2168_start_game stage=native_codec_verified fixtures={} route_enabled=0", fixtures.size());
        return true;
    } catch (...) { return rejected(); }
}

bool probeP2225ToP2168InitialWorld(ll::mod::NativeMod& mod) {
    using namespace std::string_view_literals;
    enum class Result { Converted, Unsupported, Rejected };
    struct Fixture {
        MinecraftPacketIds id;
        std::string_view name;
        std::string_view nativeBody;
        std::string_view targetBody;
        Result expected;
    };
    // Independent fixed SDK writers b36ddade9b46/2168 and312cf3a12c0e/2225.
    // Synthetic populated definitions/presets also exercise explicit refusal policy.
    static constexpr std::array<Fixture, 18> fixtures{{
        {MinecraftPacketIds::DimensionDataPacket, "dimension-empty",
            "\000"sv,
            "\000"sv, Result::Converted},
        {MinecraftPacketIds::DimensionDataPacket, "dimension-standard",
            "\001\020\145\170\141\155\160\154\145\072\156\145\147\141\164\151\166\145\177\200\006\002\320\017\357\315\253\211\147\105\043\001"
            "\376\334\272\230\166\124\062\020\000\000\000"sv,
            "\001\020\145\170\141\155\160\154\145\072\156\145\147\141\164\151\166\145\200\005\177\002\320\017\357\315\253\211\147\105\043\001"
            "\376\334\272\230\166\124\062\020"sv, Result::Converted},
        {MinecraftPacketIds::DimensionDataPacket, "dimension-populated",
            "\002\020\145\170\141\155\160\154\145\072\156\145\147\141\164\151\166\145\177\200\006\002\320\017\357\315\253\211\147\105\043\001"
            "\376\334\272\230\166\124\062\020\000\000\000\016\145\170\141\155\160\154\145\072\163\145\143\157\156\144\040\200\002\041\376\377"
            "\377\377\017\357\315\253\211\147\105\043\001\376\334\272\230\166\124\062\020\000\000\000"sv,
            "\002\020\145\170\141\155\160\154\145\072\156\145\147\141\164\151\166\145\200\005\177\002\320\017\357\315\253\211\147\105\043\001"
            "\376\334\272\230\166\124\062\020\016\145\170\141\155\160\154\145\072\163\145\143\157\156\144\240\002\040\041\376\377\377\377\017"
            "\357\315\253\211\147\105\043\001\376\334\272\230\166\124\062\020"sv, Result::Converted},
        {MinecraftPacketIds::DimensionDataPacket, "dimension-min-edge",
            "\001\010\145\144\147\145\072\155\151\156\377\377\377\377\017\002\377\377\377\377\017\377\377\377\377\017\357\315\253\211\147\105"
            "\043\001\376\334\272\230\166\124\062\020\000\000\000"sv,
            "\001\010\145\144\147\145\072\155\151\156\375\377\377\377\017\377\377\377\377\017\377\377\377\377\017\377\377\377\377\017\357\315"
            "\253\211\147\105\043\001\376\334\272\230\166\124\062\020"sv, Result::Converted},
        {MinecraftPacketIds::DimensionDataPacket, "dimension-max-edge",
            "\001\010\145\144\147\145\072\155\141\170\374\377\377\377\017\002\376\377\377\377\017\376\377\377\377\017\357\315\253\211\147\105"
            "\043\001\376\334\272\230\166\124\062\020\000\000\000"sv,
            "\001\010\145\144\147\145\072\155\141\170\376\377\377\377\017\374\377\377\377\017\376\377\377\377\017\376\377\377\377\017\357\315"
            "\253\211\147\105\043\001\376\334\272\230\166\124\062\020"sv, Result::Converted},
        {MinecraftPacketIds::DimensionDataPacket, "dimension-overflow",
            "\001\010\157\166\145\162\146\154\157\167\376\377\377\377\017\002\000\322\017\357\315\253\211\147\105\043\001\376\334\272\230\166"
            "\124\062\020\000\000\000"sv,
            ""sv, Result::Unsupported},
        {MinecraftPacketIds::DimensionDataPacket, "dimension-zero-height",
            "\001\004\172\145\162\157\000\000\000\324\017\357\315\253\211\147\105\043\001\376\334\272\230\166\124\062\020\000\000\000"sv,
            ""sv, Result::Unsupported},
        {MinecraftPacketIds::DimensionDataPacket, "dimension-negative-height",
            "\001\010\156\145\147\141\164\151\166\145\000\001\000\326\017\357\315\253\211\147\105\043\001\376\334\272\230\166\124\062\020\000"
            "\000\000"sv,
            ""sv, Result::Unsupported},
        {MinecraftPacketIds::DimensionDataPacket, "dimension-biome",
            "\001\005\142\151\157\155\145\000\200\004\002\330\017\357\315\253\211\147\105\043\001\376\334\272\230\166\124\062\020\020\155\151"
            "\156\145\143\162\141\146\164\072\160\154\141\151\156\163\000\000"sv,
            ""sv, Result::Unsupported},
        {MinecraftPacketIds::DimensionDataPacket, "dimension-cloud-height",
            "\001\005\143\154\157\165\144\000\200\004\002\332\017\357\315\253\211\147\105\043\001\376\334\272\230\166\124\062\020\000\200\002"
            "\000"sv,
            ""sv, Result::Unsupported},
        {MinecraftPacketIds::DimensionDataPacket, "dimension-render-clouds",
            "\001\006\143\154\157\165\144\163\000\200\004\002\334\017\357\315\253\211\147\105\043\001\376\334\272\230\166\124\062\020\000\000"
            "\001"sv,
            ""sv, Result::Unsupported},
        {MinecraftPacketIds::CameraPresets, "camera-empty",
            "\000"sv,
            "\000"sv, Result::Converted},
        {MinecraftPacketIds::CameraPresets, "camera-populated",
            "\002\014\145\170\141\155\160\154\145\072\142\141\163\145\000\001\000\000\240\277\001\000\000\203\102\001\000\000\160\100\001\000"
            "\000\264\301\001\000\200\366\102\001\000\000\000\076\001\001\001\000\000\240\302\000\000\242\102\001\000\000\040\302\000\000\044"
            "\102\001\000\001\000\000\114\101\001\000\000\300\077\000\000\020\300\001\000\000\200\277\000\000\000\100\000\000\100\300\001\000"
            "\000\320\100\001\000\000\052\303\001\000\000\052\103\001\001\001\001\001\001\013\145\170\141\155\160\154\145\072\141\151\155\001"
            "\001\001\000\000\120\101\000\000\140\101\001\000\000\170\101\001\000\000\000\015\145\170\141\155\160\154\145\072\143\150\151\154"
            "\144\014\145\170\141\155\160\154\145\072\142\141\163\145\001\000\000\240\277\001\000\000\203\102\001\000\000\160\100\001\000\000"
            "\264\301\001\000\200\366\102\001\000\000\000\076\001\001\001\000\000\240\302\000\000\242\102\001\000\000\040\302\000\000\044\102"
            "\001\000\001\000\000\114\101\001\000\000\300\077\000\000\020\300\001\000\000\200\277\000\000\000\100\000\000\100\300\001\000\000"
            "\320\100\001\000\000\052\303\001\000\000\052\103\001\001\001\001\001\001\013\145\170\141\155\160\154\145\072\141\151\155\001\001"
            "\001\000\000\120\101\000\000\140\101\001\000\000\170\101\001\004\000\000"sv,
            "\002\014\145\170\141\155\160\154\145\072\142\141\163\145\000\001\000\000\240\277\001\000\000\203\102\001\000\000\160\100\001\000"
            "\000\264\301\001\000\200\366\102\001\000\000\000\076\001\001\001\000\000\240\302\000\000\242\102\001\000\000\040\302\000\000\044"
            "\102\001\000\001\000\000\114\101\001\000\000\300\077\000\000\020\300\001\000\000\200\277\000\000\000\100\000\000\100\300\001\000"
            "\000\320\100\001\000\000\052\303\001\000\000\052\103\001\001\001\001\001\001\013\145\170\141\155\160\154\145\072\141\151\155\001"
            "\001\001\000\000\120\101\000\000\140\101\001\000\000\170\101\001\000\015\145\170\141\155\160\154\145\072\143\150\151\154\144\014"
            "\145\170\141\155\160\154\145\072\142\141\163\145\001\000\000\240\277\001\000\000\203\102\001\000\000\160\100\001\000\000\264\301"
            "\001\000\200\366\102\001\000\000\000\076\001\001\001\000\000\240\302\000\000\242\102\001\000\000\040\302\000\000\044\102\001\000"
            "\001\000\000\114\101\001\000\000\300\077\000\000\020\300\001\000\000\200\277\000\000\000\100\000\000\100\300\001\000\000\320\100"
            "\001\000\000\052\303\001\000\000\052\103\001\001\001\001\001\001\013\145\170\141\155\160\154\145\072\141\151\155\001\001\001\000"
            "\000\120\101\000\000\140\101\001\000\000\170\101\001\004"sv, Result::Converted},
        {MinecraftPacketIds::CameraPresets, "camera-control-schemes",
            "\005\002\143\060\000\001\000\000\240\277\001\000\000\203\102\001\000\000\160\100\001\000\000\264\301\001\000\200\366\102\001\000"
            "\000\000\076\001\001\001\000\000\240\302\000\000\242\102\001\000\000\040\302\000\000\044\102\001\000\001\000\000\114\101\001\000"
            "\000\300\077\000\000\020\300\001\000\000\200\277\000\000\000\100\000\000\100\300\001\000\000\320\100\001\000\000\052\303\001\000"
            "\000\052\103\001\001\001\001\001\001\013\145\170\141\155\160\154\145\072\141\151\155\001\001\001\000\000\120\101\000\000\140\101"
            "\001\000\000\170\101\001\000\000\000\002\143\061\000\001\000\000\240\277\001\000\000\203\102\001\000\000\160\100\001\000\000\264"
            "\301\001\000\200\366\102\001\000\000\000\076\001\001\001\000\000\240\302\000\000\242\102\001\000\000\040\302\000\000\044\102\001"
            "\000\001\000\000\114\101\001\000\000\300\077\000\000\020\300\001\000\000\200\277\000\000\000\100\000\000\100\300\001\000\000\320"
            "\100\001\000\000\052\303\001\000\000\052\103\001\001\001\001\001\001\013\145\170\141\155\160\154\145\072\141\151\155\001\001\001"
            "\000\000\120\101\000\000\140\101\001\000\000\170\101\001\001\000\000\002\143\062\000\001\000\000\240\277\001\000\000\203\102\001"
            "\000\000\160\100\001\000\000\264\301\001\000\200\366\102\001\000\000\000\076\001\001\001\000\000\240\302\000\000\242\102\001\000"
            "\000\040\302\000\000\044\102\001\000\001\000\000\114\101\001\000\000\300\077\000\000\020\300\001\000\000\200\277\000\000\000\100"
            "\000\000\100\300\001\000\000\320\100\001\000\000\052\303\001\000\000\052\103\001\001\001\001\001\001\013\145\170\141\155\160\154"
            "\145\072\141\151\155\001\001\001\000\000\120\101\000\000\140\101\001\000\000\170\101\001\002\000\000\002\143\063\000\001\000\000"
            "\240\277\001\000\000\203\102\001\000\000\160\100\001\000\000\264\301\001\000\200\366\102\001\000\000\000\076\001\001\001\000\000"
            "\240\302\000\000\242\102\001\000\000\040\302\000\000\044\102\001\000\001\000\000\114\101\001\000\000\300\077\000\000\020\300\001"
            "\000\000\200\277\000\000\000\100\000\000\100\300\001\000\000\320\100\001\000\000\052\303\001\000\000\052\103\001\001\001\001\001"
            "\001\013\145\170\141\155\160\154\145\072\141\151\155\001\001\001\000\000\120\101\000\000\140\101\001\000\000\170\101\001\003\000"
            "\000\002\143\064\000\001\000\000\240\277\001\000\000\203\102\001\000\000\160\100\001\000\000\264\301\001\000\200\366\102\001\000"
            "\000\000\076\001\001\001\000\000\240\302\000\000\242\102\001\000\000\040\302\000\000\044\102\001\000\001\000\000\114\101\001\000"
            "\000\300\077\000\000\020\300\001\000\000\200\277\000\000\000\100\000\000\100\300\001\000\000\320\100\001\000\000\052\303\001\000"
            "\000\052\103\001\001\001\001\001\001\013\145\170\141\155\160\154\145\072\141\151\155\001\001\001\000\000\120\101\000\000\140\101"
            "\001\000\000\170\101\001\004\000\000"sv,
            "\005\002\143\060\000\001\000\000\240\277\001\000\000\203\102\001\000\000\160\100\001\000\000\264\301\001\000\200\366\102\001\000"
            "\000\000\076\001\001\001\000\000\240\302\000\000\242\102\001\000\000\040\302\000\000\044\102\001\000\001\000\000\114\101\001\000"
            "\000\300\077\000\000\020\300\001\000\000\200\277\000\000\000\100\000\000\100\300\001\000\000\320\100\001\000\000\052\303\001\000"
            "\000\052\103\001\001\001\001\001\001\013\145\170\141\155\160\154\145\072\141\151\155\001\001\001\000\000\120\101\000\000\140\101"
            "\001\000\000\170\101\001\000\002\143\061\000\001\000\000\240\277\001\000\000\203\102\001\000\000\160\100\001\000\000\264\301\001"
            "\000\200\366\102\001\000\000\000\076\001\001\001\000\000\240\302\000\000\242\102\001\000\000\040\302\000\000\044\102\001\000\001"
            "\000\000\114\101\001\000\000\300\077\000\000\020\300\001\000\000\200\277\000\000\000\100\000\000\100\300\001\000\000\320\100\001"
            "\000\000\052\303\001\000\000\052\103\001\001\001\001\001\001\013\145\170\141\155\160\154\145\072\141\151\155\001\001\001\000\000"
            "\120\101\000\000\140\101\001\000\000\170\101\001\001\002\143\062\000\001\000\000\240\277\001\000\000\203\102\001\000\000\160\100"
            "\001\000\000\264\301\001\000\200\366\102\001\000\000\000\076\001\001\001\000\000\240\302\000\000\242\102\001\000\000\040\302\000"
            "\000\044\102\001\000\001\000\000\114\101\001\000\000\300\077\000\000\020\300\001\000\000\200\277\000\000\000\100\000\000\100\300"
            "\001\000\000\320\100\001\000\000\052\303\001\000\000\052\103\001\001\001\001\001\001\013\145\170\141\155\160\154\145\072\141\151"
            "\155\001\001\001\000\000\120\101\000\000\140\101\001\000\000\170\101\001\002\002\143\063\000\001\000\000\240\277\001\000\000\203"
            "\102\001\000\000\160\100\001\000\000\264\301\001\000\200\366\102\001\000\000\000\076\001\001\001\000\000\240\302\000\000\242\102"
            "\001\000\000\040\302\000\000\044\102\001\000\001\000\000\114\101\001\000\000\300\077\000\000\020\300\001\000\000\200\277\000\000"
            "\000\100\000\000\100\300\001\000\000\320\100\001\000\000\052\303\001\000\000\052\103\001\001\001\001\001\001\013\145\170\141\155"
            "\160\154\145\072\141\151\155\001\001\001\000\000\120\101\000\000\140\101\001\000\000\170\101\001\003\002\143\064\000\001\000\000"
            "\240\277\001\000\000\203\102\001\000\000\160\100\001\000\000\264\301\001\000\200\366\102\001\000\000\000\076\001\001\001\000\000"
            "\240\302\000\000\242\102\001\000\000\040\302\000\000\044\102\001\000\001\000\000\114\101\001\000\000\300\077\000\000\020\300\001"
            "\000\000\200\277\000\000\000\100\000\000\100\300\001\000\000\320\100\001\000\000\052\303\001\000\000\052\103\001\001\001\001\001"
            "\001\013\145\170\141\155\160\154\145\072\141\151\155\001\001\001\000\000\120\101\000\000\140\101\001\000\000\170\101\001\004"sv, Result::Converted},
        {MinecraftPacketIds::CameraPresets, "camera-minimal",
            "\001\007\155\151\156\151\155\141\154\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000"sv,
            "\001\007\155\151\156\151\155\141\154\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000"sv, Result::Converted},
        {MinecraftPacketIds::CameraPresets, "camera-inherit-no-parent",
            "\001\007\151\156\150\145\162\151\164\000\001\000\000\240\277\001\000\000\203\102\001\000\000\160\100\001\000\000\264\301\001\000"
            "\200\366\102\001\000\000\000\076\001\001\001\000\000\240\302\000\000\242\102\001\000\000\040\302\000\000\044\102\001\000\001\000"
            "\000\114\101\001\000\000\300\077\000\000\020\300\001\000\000\200\277\000\000\000\100\000\000\100\300\001\000\000\320\100\001\000"
            "\000\052\303\001\000\000\052\103\001\001\001\001\001\001\013\145\170\141\155\160\154\145\072\141\151\155\001\001\001\000\000\120"
            "\101\000\000\140\101\001\000\000\170\101\001\002\001\000"sv,
            "\001\007\151\156\150\145\162\151\164\000\001\000\000\240\277\001\000\000\203\102\001\000\000\160\100\001\000\000\264\301\001\000"
            "\200\366\102\001\000\000\000\076\001\001\001\000\000\240\302\000\000\242\102\001\000\000\040\302\000\000\044\102\001\000\001\000"
            "\000\114\101\001\000\000\300\077\000\000\020\300\001\000\000\200\277\000\000\000\100\000\000\100\300\001\000\000\320\100\001\000"
            "\000\052\303\001\000\000\052\103\001\001\001\001\001\001\013\145\170\141\155\160\154\145\072\141\151\155\001\001\001\000\000\120"
            "\101\000\000\140\101\001\000\000\170\101\001\002"sv, Result::Converted},
        {MinecraftPacketIds::CameraPresets, "camera-inherit-parent",
            "\001\007\151\156\150\145\162\151\164\014\145\170\141\155\160\154\145\072\142\141\163\145\001\000\000\240\277\001\000\000\203\102"
            "\001\000\000\160\100\001\000\000\264\301\001\000\200\366\102\001\000\000\000\076\001\001\001\000\000\240\302\000\000\242\102\001"
            "\000\000\040\302\000\000\044\102\001\000\001\000\000\114\101\001\000\000\300\077\000\000\020\300\001\000\000\200\277\000\000\000"
            "\100\000\000\100\300\001\000\000\320\100\001\000\000\052\303\001\000\000\052\103\001\001\001\001\001\001\013\145\170\141\155\160"
            "\154\145\072\141\151\155\001\001\001\000\000\120\101\000\000\140\101\001\000\000\170\101\001\002\001\000"sv,
            ""sv, Result::Unsupported},
        {MinecraftPacketIds::CameraPresets, "camera-starting-rotation",
            "\001\005\163\164\141\162\164\000\001\000\000\240\277\001\000\000\203\102\001\000\000\160\100\001\000\000\264\301\001\000\200\366"
            "\102\001\000\000\000\076\001\001\001\000\000\240\302\000\000\242\102\001\000\000\040\302\000\000\044\102\001\000\001\000\000\114"
            "\101\001\000\000\300\077\000\000\020\300\001\000\000\200\277\000\000\000\100\000\000\100\300\001\000\000\320\100\001\000\000\052"
            "\303\001\000\000\052\103\001\001\001\001\001\001\013\145\170\141\155\160\154\145\072\141\151\155\001\001\001\000\000\120\101\000"
            "\000\140\101\001\000\000\170\101\001\002\000\001\000\000\064\302\000\000\264\102"sv,
            ""sv, Result::Unsupported},
    }};
    auto classify = [](auto status) {
        using Status = decltype(status);
        switch (status) {
        case Status::Converted: return Result::Converted;
        case Status::Unsupported: return Result::Unsupported;
        default: return Result::Rejected;
        }
    };
    std::string_view fixtureName;
    std::string_view phase = "factory";
    std::size_t consumed = 0;
    auto rejected = [&] {
        mod.getLogger().warn(
            "MagicStar p2168_initial_world stage=native_codec_rejected fixture={} phase={} consumed={} route_enabled=0",
            fixtureName, phase, consumed);
        return false;
    };
    try {
        {
            // Ask the native writer for the nested enum representation directly.
            fixtureName = "camera-native-aim-mode";
            phase = "native_writer";
            auto native = MinecraftPackets::createPacket(MinecraftPacketIds::CameraPresets);
            if (!native) { return rejected(); }
            std::string seed(25, '\0');
            seed[0] = '\1';
            ReadOnlyBinaryStream input(std::string_view(seed), false);
            if (!native->_read(input) || input.mHasOverflowed || input.mReadPointer != seed.size()) {
                return rejected();
            }
            auto& packet = static_cast<CameraPresetsPacket&>(*native);
            auto& preset = packet.mCameraPresets->mPresets->front();
            auto& aim = preset.mAimAssist->emplace();
            aim.mTargetMode->emplace(CameraAimAssist::TargetMode::Distance);
            BinaryStream encoded;
            native->write(encoded);
            auto directory = mod.getDataDir() / "p2168-initial-world-codec";
            std::filesystem::create_directories(directory);
            std::ofstream file(directory / "camera-native-aim-mode.native.bin", std::ios::binary);
            file.write(encoded.mBuffer.data(), static_cast<std::streamsize>(encoded.mBuffer.size()));
            file.close();
            if (!file) { return rejected(); }
            mod.getLogger().info(
                "MagicStar p2168_initial_world stage=native_camera_aim_exported bytes={} route_enabled=0",
                encoded.mBuffer.size());
        }
        for (auto const& fixture : fixtures) {
            fixtureName = fixture.name;
            consumed = 0;
            auto convert = [&](std::string_view body, std::string& output) {
                if (fixture.id == MinecraftPacketIds::DimensionDataPacket) {
                    return classify(packet_adapters::convertP2225DimensionDataToP2168(body, output));
                }
                return classify(packet_adapters::convertP2225CameraPresetsToP1001(body, output));
            };
            phase = "reference";
            std::string target = "preserved";
            if (convert(fixture.nativeBody, target) != fixture.expected
                || target != (fixture.expected == Result::Converted
                    ? fixture.targetBody : "preserved"sv)) { return rejected(); }
            phase = "factory";
            auto native = MinecraftPackets::createPacket(fixture.id);
            if (!native || native->getId() != fixture.id) { return rejected(); }
            phase = "read";
            ReadOnlyBinaryStream input(fixture.nativeBody, false);
            if (!native->_read(input) || input.mHasOverflowed
                || input.mReadPointer != fixture.nativeBody.size()) {
                consumed = input.mReadPointer;
                return rejected();
            }
            consumed = input.mReadPointer;
            phase = "rewrite";
            BinaryStream encoded;
            native->write(encoded);
            if (encoded.mBuffer != fixture.nativeBody) { return rejected(); }
            auto roundtrip = MinecraftPackets::createPacket(fixture.id);
            ReadOnlyBinaryStream canonicalInput(std::string_view(encoded.mBuffer), false);
            if (!roundtrip || !roundtrip->_read(canonicalInput) || canonicalInput.mHasOverflowed
                || canonicalInput.mReadPointer != encoded.mBuffer.size()) { return rejected(); }
            BinaryStream reencoded;
            roundtrip->write(reencoded);
            if (reencoded.mBuffer != encoded.mBuffer) { return rejected(); }
            phase = "conversion";
            target = "preserved";
            if (convert(encoded.mBuffer, target) != fixture.expected
                || target != (fixture.expected == Result::Converted
                    ? fixture.targetBody : "preserved"sv)) { return rejected(); }
            if (fixture.expected == Result::Converted) {
                phase = "wrapper";
                packet_adapters::P1001BodyPacket wrapped(*native, target);
                BinaryStream body;
                wrapped.write(body);
                if (body.mBuffer != target || wrapped.getId() != native->getId()
                    || wrapped.mPriority != native->mPriority || wrapped.mReliability != native->mReliability
                    || wrapped.mSenderSubId != native->mSenderSubId || wrapped.mHandler != native->mHandler
                    || wrapped.mIsHandled != native->mIsHandled || wrapped.mReceiveTimepoint != native->mReceiveTimepoint
                    || wrapped.mCompressible != native->mCompressible) { return rejected(); }
                // Export fixed synthetic controls for the independent target reader.
                phase = "fixture_export";
                auto directory = mod.getDataDir() / "p2168-initial-world-codec";
                std::filesystem::create_directories(directory);
                auto name = std::string(fixture.name);
                std::ofstream nativeFile(directory / (name + ".native.bin"), std::ios::binary);
                std::ofstream targetFile(directory / (name + ".target.bin"), std::ios::binary);
                nativeFile.write(encoded.mBuffer.data(), static_cast<std::streamsize>(encoded.mBuffer.size()));
                targetFile.write(target.data(), static_cast<std::streamsize>(target.size()));
                nativeFile.close();
                targetFile.close();
                if (!nativeFile || !targetFile) { return rejected(); }
            }
        }
        mod.getLogger().info(
            "MagicStar p2168_initial_world stage=native_codec_verified fixtures={} route_enabled=0", fixtures.size());
        return true;
    } catch (...) { return rejected(); }
}

bool validateP2225LoadingEnd(ll::mod::NativeMod& mod) {
    try {
        for (auto body : {packet_adapters::kP2225InitialLoadingEndBody,
                          std::string_view("\x04\x01\x2c\x01\x00\x00", 6)}) {
            auto packet = MinecraftPackets::createPacket(MinecraftPacketIds::ServerboundLoadingScreenPacket);
            if (!packet) { return false; }
            ReadOnlyBinaryStream input(body, false);
            if (!packet->_read(input) || input.mHasOverflowed || input.mReadPointer != body.size()) { return false; }
            BinaryStream encoded;
            packet->write(encoded);
            if (encoded.mBuffer != body) { return false; }
        }
        mod.getLogger().info("MagicStar latest_loading_end stage=native_verified");
        return true;
    } catch (...) { return false; }
}

bool validateP2225ToP1001Startup(ll::mod::NativeMod& mod) {
    if (!validateLatestResourcePacksAbi(mod) || !validateLatestPlayerAuthInputAbi(mod) || !validateLatestChunkAbi(mod)
        || !validateLatestInventoryAbi(mod) || !validateLatestPlayerMovementAbi(mod) || !validateLatestPlayerListAbi(mod)
        || !validateLatestInventoryTransactionAbi(mod) || !validateP2225LoadingEnd(mod)) { return false; }
#if MAGICSTAR_MANAGED_RAKNET_LAB
    try {
        using namespace std::string_view_literals;
        // A definition has a string type and optional easing on each frame.
        // CameraInstruction uses a different encoding, even for the same curve.
        constexpr auto definition =
            "\x01\x0d" "magicstar:arc" "\0\0\x80\x3f" "\x06" "linear"
            "\x02" "\0\0\0\0\0\0\0\0\0\0\0\0" "\0\0\x80\x3f\0\0\0\x40\0\0\x40\x40"
            "\x02" "\0\0\0\0\0\0\0\0\0" "\0\0\x80\x3f\0\0\x80\x3f\x01\x07" "in_quad"
            "\x01" "\0\0\0\0\0\0\x34\x42\0\0\0\0\0\0\x80\x3f\x01\x06" "linear"sv;
        constexpr auto instruction =
            "\0\0\0\0\0\x01" "\0\0\xb4\x42\0\0\x80\x3f\x06" "linear" "\0"
            "\x01\0\0\x80\x3f\x01\x02" "\0\0\0\0\0\0\0\0\0\0\0\0" "\0\0\x80\x3f\0\0\0\x40\0\0\x40\x40"
            "\x01\0\0\x80\x3f\0\0\x80\x3f\x07" "in_quad"
            "\x01\0\0\0\0\0\0\x34\x42\0\0\0\0\0\0\x80\x3f\x06" "linear"
            "\x0d" "magicstar:arc" "\x01\x01\xd6\xff\xff\xff\xff\xff\xff\xff\x01\0"sv;
        auto verifyCamera = [&](MinecraftPacketIds id, std::string_view fixture, auto validate) {
            auto packet = MinecraftPackets::createPacket(id);
            ReadOnlyBinaryStream input(fixture, false);
            if (!packet || !packet->_read(input) || input.mHasOverflowed || input.mReadPointer != fixture.size()) {
                mod.getLogger().warn("MagicStar camera_motion stage=read_failed id={} consumed={} bytes={}",
                                     static_cast<int>(id), input.mReadPointer, fixture.size());
                return false;
            }
            BinaryStream body;
            packet->write(body);
            if (body.mBuffer != fixture || !validate(body.mBuffer)) {
                mod.getLogger().warn("MagicStar camera_motion stage=write_failed id={} bytes={}",
                                     static_cast<int>(id), body.mBuffer.size());
                return false;
            }
            mod.getLogger().info("MagicStar camera_motion stage=native_verified id={} bytes={}",
                                 static_cast<int>(id), fixture.size());
            return true;
        };
        if (!verifyCamera(MinecraftPacketIds::CameraSpline, definition, packet_adapters::ValidateCameraSplineDefinitions) ||
            !verifyCamera(MinecraftPacketIds::CameraInstruction, instruction, packet_adapters::ValidateP2225CameraInstruction))
            return false;
    } catch (...) { return false; }
#endif
    try {
        auto native = MinecraftPackets::createPacket(MinecraftPacketIds::CameraPresets);
        if (!native) { return false; }
        for (unsigned count = 0; count < 2; ++count) {
            if (count != 0) {
                std::string fixture(25, '\0');
                fixture[0] = '\1';
                ReadOnlyBinaryStream seeded(std::string_view(fixture), false);
                if (!native->_read(seeded) || seeded.mHasOverflowed || seeded.mReadPointer != fixture.size()) { return false; }
            }
            BinaryStream body;
            native->write(body);
            auto decoded = MinecraftPackets::createPacket(MinecraftPacketIds::CameraPresets);
            ReadOnlyBinaryStream input(std::string_view(body.mBuffer), false);
            if (!decoded || !decoded->_read(input) || input.mHasOverflowed
                || input.mReadPointer != body.mBuffer.size()) { return false; }
            BinaryStream roundtrip;
            decoded->write(roundtrip);
            std::string target;
            if (roundtrip.mBuffer != body.mBuffer
                || packet_adapters::convertP2225CameraPresetsToP1001(body.mBuffer, target)
                    != packet_adapters::CameraPresetsStatus::Converted
                || target.size() + 2 * count != body.mBuffer.size()) { return false; }
            if (count != 0) {
                for (std::size_t length = 0; length < body.mBuffer.size(); ++length) {
                    std::string preserved = "unchanged";
                    if (packet_adapters::convertP2225CameraPresetsToP1001(
                            std::string_view(body.mBuffer).substr(0, length), preserved)
                            == packet_adapters::CameraPresetsStatus::Converted || preserved != "unchanged") { return false; }
                }
                auto inherited = body.mBuffer;
                inherited[2] = '\1';
                inherited.insert(3, 1, 'p');
                inherited[inherited.size() - 2] = '\1';
                std::string preserved = "unchanged";
                if (packet_adapters::convertP2225CameraPresetsToP1001(inherited, preserved)
                        != packet_adapters::CameraPresetsStatus::Unsupported || preserved != "unchanged") { return false; }
            }
            mod.getLogger().info("MagicStar latest_camera stage=native_verified presets={} bytes={} target_bytes={}",
                                      count, body.mBuffer.size(), target.size());
        }
    } catch (...) { return false; }
    try {
        auto native = MinecraftPackets::createPacket(MinecraftPacketIds::CreativeContent);
        if (!native) { return false; }
        for (unsigned populated = 0; populated < 2; ++populated) {
            if (populated) {
                // Air must retain its native fields before conversion to the legacy short form.
                std::string fixture(18, '\0');
                fixture[0] = fixture[1] = fixture[9] = fixture[10] = '\1';
                ReadOnlyBinaryStream seeded(std::string_view(fixture), false);
                auto read = native->_read(seeded);
                if (!read || seeded.mHasOverflowed || seeded.mReadPointer != fixture.size()) {
                    mod.getLogger().warn("MagicStar latest_creative stage=seed_rejected consumed={} bytes={} overflow={}",
                                              seeded.mReadPointer, fixture.size(), seeded.mHasOverflowed);
                    return false;
                }
            }
            BinaryStream body;
            native->write(body);
            auto decoded = MinecraftPackets::createPacket(MinecraftPacketIds::CreativeContent);
            ReadOnlyBinaryStream input(std::string_view(body.mBuffer), false);
            if (!decoded || !decoded->_read(input) || input.mHasOverflowed
                || input.mReadPointer != body.mBuffer.size()) { return false; }
            BinaryStream roundtrip;
            decoded->write(roundtrip);
            std::string target;
            if (roundtrip.mBuffer != body.mBuffer
                || packet_adapters::convertP2225CreativeContentToP1001(body.mBuffer, target)
                    != packet_adapters::P2225InventoryConversionStatus::Converted
                || target.size() != (populated ? 11U : 2U)) {
                mod.getLogger().warn("MagicStar latest_creative stage=conversion_rejected bytes={} target_bytes={}",
                                          body.mBuffer.size(), target.size());
                return false;
            }
            mod.getLogger().info("MagicStar latest_creative stage=native_verified populated={} bytes={} target_bytes={}",
                                      populated, body.mBuffer.size(), target.size());
        }
    } catch (...) { return false; }
    try {
        auto actor = MinecraftPackets::createPacket(MinecraftPacketIds::SetActorData);
        std::string fixture("\1\1\2\2\2\x0a\0\0\5", 9);
        ReadOnlyBinaryStream input(std::string_view(fixture), false);
        if (!actor || !actor->_read(input) || input.mHasOverflowed || input.mReadPointer != fixture.size()) { return false; }
        BinaryStream encoded;
        actor->write(encoded);
        std::string target;
        if (encoded.mBuffer != fixture
            || packet_adapters::convertP2225ActorDataToP1001(encoded.mBuffer, target)
                != packet_adapters::P2225ActorDataConversionStatus::Converted
            || target != std::string("\1\1\2\2\x0a\0\0\5", 8)) { return false; }
        mod.getLogger().info("MagicStar latest_actor_data stage=native_verified bytes=9 target_bytes=8");
    } catch (...) { return false; }
    try {
        auto actor = MinecraftPackets::createPacket(MinecraftPacketIds::AddActor);
        if (!actor) { return false; }
        std::string prefix(2, '\1');
        auto text = [&](std::string_view value) {
            packet_adapters::wire::appendVarUInt32(prefix, static_cast<std::uint32_t>(value.size()));
            prefix.append(value);
        };
        text("minecraft:pig");
        prefix.append(40, '\0');
        prefix.push_back(1);
        text("minecraft:health");
        prefix.append(12, '\0');
        std::string metadata("\1\2\2\2\x0a\0\0", 7);
        std::string links("\1\2\4\1\0\0", 6);
        links.append(4, '\0');
        auto fixture = prefix + metadata + links + '\0';
        auto expected = prefix + std::string("\1\2\2\x0a\0\0", 6) + links;
        ReadOnlyBinaryStream seeded(std::string_view(fixture), false);
        if (!actor->_read(seeded) || seeded.mHasOverflowed || seeded.mReadPointer != fixture.size()) {
            mod.getLogger().warn("MagicStar latest_add_actor stage=seed_rejected consumed={} bytes={}",
                seeded.mReadPointer, fixture.size());
            return false;
        }
        BinaryStream encoded;
        actor->write(encoded);
        std::string target;
        if (encoded.mBuffer != fixture
            || packet_adapters::convertP2225AddActorToP1001(encoded.mBuffer, target)
                != packet_adapters::P2225ActorDataConversionStatus::Converted || target != expected) { return false; }
        for (std::size_t end = 0; end < fixture.size(); ++end) {
            if (packet_adapters::convertP2225AddActorToP1001(std::string_view(fixture).substr(0, end), target)
                    == packet_adapters::P2225ActorDataConversionStatus::Converted || target != expected) { return false; }
        }
        mod.getLogger().info("MagicStar latest_add_actor stage=native_verified bytes={} target_bytes={}",
            fixture.size(), target.size());
    } catch (...) { return false; }
    try {
        auto inventory = MinecraftPackets::createPacket(MinecraftPacketIds::InventoryContent);
        auto actor = MinecraftPackets::createPacket(MinecraftPacketIds::AddItemActor);
        if (!inventory || !actor) { return false; }
        ItemStack stone;
        stone.reinit(std::string_view{"minecraft:stone"}, 2, 0);
        if (stone.isNull()) { return false; }
        stone.serverInitNetId();
        static_cast<InventoryContentPacket&>(*inventory).mSlots.get().emplace_back(stone);
        BinaryStream inventoryBody;
        inventory->write(inventoryBody);
        packet_adapters::detail::P2225InventoryCursor itemCursor(inventoryBody.mBuffer);
        (void)itemCursor.var32();
        if (itemCursor.var32() != 1) { return false; }
        auto itemStart = itemCursor.offset();
        packet_adapters::detail::P2225InventoryWriter itemWriter;
        if (!packet_adapters::detail::copyP2225InventoryItem(itemCursor, itemWriter)) { return false; }
        auto item = itemCursor.since(itemStart);
        std::string prefix("\2\3", 2);
        std::string position(24, '\0');
        auto fixture = prefix + std::string(item) + position + std::string("\1\2\2\2\x0a\1", 6);
        ReadOnlyBinaryStream seeded(std::string_view(fixture), false);
        if (!actor->_read(seeded) || seeded.mHasOverflowed || seeded.mReadPointer != fixture.size()) { return false; }
        BinaryStream encoded;
        actor->write(encoded);
        std::string target;
        if (encoded.mBuffer != fixture
            || packet_adapters::convertP2225AddItemActorToP1001(encoded.mBuffer, target)
                != packet_adapters::P2225ActorDataConversionStatus::Converted) { return false; }
        auto expected = target;
        packet_adapters::detail::StartGameCursor legacy(target);
        legacy.var64(); legacy.var64();
        auto signedId = legacy.signed32();
        auto itemIdBits = static_cast<std::uint16_t>(static_cast<unsigned char>(item[0]))
            | (static_cast<std::uint16_t>(static_cast<unsigned char>(item[1])) << 8);
        if (signedId != std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(itemIdBits))
            || legacy.byte() != 2 || legacy.byte() != 0 || legacy.var32() != 0
            || !legacy.boolean()) { return false; }
        (void)legacy.signed32();
        auto projectedBlock = legacy.signed32();
        if (projectedBlock == 0) { return false; }
        for (std::size_t end = 0; end < fixture.size(); ++end) {
            if (packet_adapters::convertP2225AddItemActorToP1001(std::string_view(fixture).substr(0, end), target)
                    == packet_adapters::P2225ActorDataConversionStatus::Converted || target != expected) { return false; }
        }
        mod.getLogger().info("MagicStar latest_add_item stage=native_verified bytes={} target_bytes={}",
            fixture.size(), target.size());
    } catch (...) { return false; }
    try {
        // Distinguish public ingredient grammars against the installed native reader.
        for (unsigned candidate = 0; candidate < 2; ++candidate) {
            std::string fixture;
            fixture.push_back(0); // shaped vector
            fixture.push_back(1); // one shapeless recipe
            fixture.push_back(1); fixture.push_back('x');
            fixture.push_back(1); // one ingredient
            if (candidate == 0) {
                fixture.append("\0\xfe\xff\3\2", 5); // Go empty/aux/count
            } else {
                fixture.append("\0\0\1\0", 4); // variant/type/u16 stack
            }
            fixture.push_back(0); // results
            fixture.append(16, '\0');
            fixture.push_back(0); fixture.push_back(0); // tag/priority
            fixture.push_back(0); fixture.push_back(1); // absent unlock/net ID
            fixture.append(10, '\0'); // remaining vectors/clear
            auto native = MinecraftPackets::createPacket(MinecraftPacketIds::CraftingData);
            if (!native) { return false; }
            ReadOnlyBinaryStream input(std::string_view(fixture), false);
            auto read = native->_read(input);
            BinaryStream encoded;
            if (read && !input.mHasOverflowed && input.mReadPointer == fixture.size()) { native->write(encoded); }
            std::string target;
            packet_adapters::P2225CraftingDataDiagnostics diagnostics;
            auto converted = encoded.mBuffer == fixture
                && packet_adapters::convertP2225CraftingDataToP1001(encoded.mBuffer, target, &diagnostics)
                    == packet_adapters::P2225InventoryConversionStatus::Converted;
            if (candidate == 0 && (!converted || diagnostics.filteredAbsentUnlockCount != 1
                || target != std::string(5, '\0'))) { return false; }
            mod.getLogger().info(
                "MagicStar latest_crafting stage=ingredient_probe candidate={} consumed={} bytes={} overflow={} roundtrip={}",
                candidate, input.mReadPointer, fixture.size(), input.mHasOverflowed, encoded.mBuffer == fixture);
        }
    } catch (...) { return false; }
    try {
        auto canonical = MinecraftPackets::createPacket(MinecraftPacketIds::StartGame);
        if (!canonical || canonical->getId() != MinecraftPacketIds::StartGame) { return false; }
        auto& startGame = static_cast<StartGamePacket&>(*canonical);
        startGame.mBlockNetworkIdsAreHashes = true;
        startGame.mServerEnabledClientSideGeneration = false;
        BinaryStream disabled;
        canonical->write(disabled);
        std::string disabledOutput;
        packet_adapters::P2225StartGameRegistryFields disabledRegistry;
        auto disabledStatus = packet_adapters::convertP2225StartGameToP1001(disabled.mBuffer, disabledOutput, disabledRegistry);
        startGame.mServerEnabledClientSideGeneration = true;
        BinaryStream enabled;
        canonical->write(enabled);
        std::string enabledOutput;
        packet_adapters::P2225StartGameRegistryFields enabledRegistry;
        auto enabledStatus = packet_adapters::convertP2225StartGameToP1001(enabled.mBuffer, enabledOutput, enabledRegistry);
        if (disabledStatus != packet_adapters::StartGameConversionStatus::Converted
            || enabledStatus != packet_adapters::StartGameConversionStatus::Converted
            || disabled.mBuffer == enabled.mBuffer || disabledOutput != enabledOutput
            || disabledRegistry.checksum != static_cast<std::uint64_t>(startGame.mServerBlockTypeRegistryChecksum)
            || disabledRegistry.blockProperties != startGame.mBlockProperties.get().size() || !disabledRegistry.hashes
            || enabledRegistry.checksum != disabledRegistry.checksum
            || enabledRegistry.blockProperties != disabledRegistry.blockProperties || !enabledRegistry.hashes) {
            mod.getLogger().warn("MagicStar latest_start_game stage=factory_conversion_rejected status={} bytes={}",
                static_cast<int>(disabledStatus), disabled.mBuffer.size());
            return false;
        }
        startGame.mServerBlockTypeRegistryChecksum = packet_adapters::kP1001BlockStateChecksum;
        BinaryStream targetRegistry;
        canonical->write(targetRegistry);
        std::string targetRegistryOutput;
        packet_adapters::P2225StartGameRegistryFields targetRegistryFields;
        if (packet_adapters::convertP2225StartGameToP1001(targetRegistry.mBuffer, targetRegistryOutput, targetRegistryFields)
                != packet_adapters::StartGameConversionStatus::Converted
            || targetRegistryOutput != enabledOutput
            || targetRegistryFields.checksum != packet_adapters::kP1001BlockStateChecksum) { return false; }
        packet_adapters::P1001BodyPacket wrapper(*canonical, disabledOutput);
        BinaryStream wrapped;
        wrapper.write(wrapped);
        if (wrapped.mBuffer != disabledOutput || wrapper.getId() != canonical->getId()
            || wrapper.getName() != canonical->getName() || wrapper.mPriority != canonical->mPriority
            || wrapper.mReliability != canonical->mReliability || wrapper.mSenderSubId != canonical->mSenderSubId
            || wrapper.mIsHandled != canonical->mIsHandled || wrapper.mReceiveTimepoint != canonical->mReceiveTimepoint
            || wrapper.mHandler != canonical->mHandler || wrapper.mCompressible != canonical->mCompressible) { return false; }
        mod.getLogger().info("MagicStar latest_start_game stage=native_factory_verified bytes={} target_bytes={}",
            disabled.mBuffer.size(), disabledOutput.size());
        return true;
    } catch (...) {}
    mod.getLogger().warn("MagicStar latest_start_game stage=native_factory_rejected");
    return false;
}

} // namespace magicstar::native
#endif
