#include "MagicStar/MagicStar.h"

#if MAGICSTAR_MANAGED_RAKNET_LAB
#include "MagicStar/Native/DiagnosticEnvironment.h"
#include "MagicStar/Native/NetworkIdentity.h"
#include "ll/api/mod/NativeMod.h"
#include "ll/api/service/Bedrock.h"
#include "mc/deps/core/utility/BinaryStream.h"
#include "mc/deps/core/utility/ReadOnlyBinaryStream.h"
#include "mc/legacy/ActorRuntimeID.h"
#include "mc/network/MinecraftPackets.h"
#include "mc/network/packet/InventoryTransactionPacket.h"
#include "mc/network/packet/LegacySetSlot.h"
#include "mc/platform/UUID.h"
#include "mc/world/actor/player/Player.h"
#include "mc/world/inventory/transaction/InventoryAction.h"
#include "mc/world/inventory/transaction/InventoryTransactionItemGroup.h"
#include "mc/world/level/Level.h"

namespace magicstar {
namespace {

std::atomic_bool exchangeReady{};

Player* activePlayer(AuthenticatedPlayerIdentity const& identity, SessionIdentity const& connection) {
    const auto level = ll::service::getLevel();
    auto* player = level ? level->getRuntimePlayer(ActorRuntimeID{identity.runtime_id}) : nullptr;
    if (!player || !player->isPlayerInitialized() || !player->isAlive() || player->isSpectator() ||
        player->getClientSubId() != SubClientId::PrimaryClient || player->getUuid().asString() != identity.uuid ||
        player->getRuntimeID().rawID != identity.runtime_id ||
        !native::matchesSessionIdentity(player->getNetworkIdentifier(), connection)) return nullptr;
    return player;
}

std::optional<P2259OffhandSwap::Hands> readHands(Player& player) {
    const auto slot = player.getSelectedItemSlot();
    if (slot < 0 || slot >= 9) return std::nullopt;
    auto const& main = player.getSelectedItem();
    auto const& offhand = player.getOffhandSlot();
    if (main.isNull() == offhand.isNull()) return std::nullopt;
    auto const& shield = main.isNull() ? offhand : main;
    if (shield.mCount != 1 || shield.getTypeName() != "minecraft:shield") return std::nullopt;
    auto const* id = std::get_if<ItemStackNetId>(&shield.mNetIdVariant.get().mVariant.get());
    if (!id || id->mRawId <= 0) return std::nullopt;
    return P2259OffhandSwap::Hands{player.getRuntimeID().rawID, slot, id->mRawId, main.isNull()};
}

InventorySource container(ContainerID id) {
    InventorySource source;
    source.mType = InventorySourceType::ContainerInventory;
    source.mContainerId = id;
    source.mFlags = InventorySource::InventorySourceFlags::NoFlag;
    return source;
}

std::string_view descriptorMismatch(NetworkItemStackDescriptor const& actual, NetworkItemStackDescriptor const& expected) {
    if (expected.isNull() != actual.isNull()) return "presence_mismatch";
    if (expected.isNull()) return {};
    auto const* id = std::get_if<ItemStackNetId>(&actual.mNetIdVariant.get().mVariant.get());
    auto const* wanted = std::get_if<ItemStackNetId>(&expected.mNetIdVariant.get().mVariant.get());
    if (!id || !wanted) return "missing_stack_id";
    if (id->mRawId <= 0) return actual.mIncludeNetIds ? "invalid_stack_id" : "omitted_stack_id";
    if (id->mRawId != wanted->mRawId) return "stack_id_mismatch";
    if (actual.getIdAux() != expected.getIdAux()) return "item_mismatch";
    if (actual.mStackSize != expected.mStackSize) return "count_mismatch";
    if (actual.mUserDataBuffer.get() != expected.mUserDataBuffer.get()) return "item_data_mismatch";
    if (actual.mBlockRuntimeId != expected.mBlockRuntimeId) return "block_mismatch";
    return {};
}

// Use BDS's own packet writer and check the two named containers independently.
// The transaction stores its action lists in an unordered map.
std::string_view buildExchange(ItemStack const& main, ItemStack const& offhand,
                               P2259OffhandSwap::Hands const& hands, std::string& frame) {
    const auto inventory = container(ContainerID::Inventory);
    const auto other = container(ContainerID::Offhand);
    InventoryAction hotbar(inventory, hands.hotbarSlot, main, offhand);
    InventoryAction left(other, 0, offhand, main);
    const NetworkItemStackDescriptor shield(hands.inOffhand ? offhand : main);
    auto const* id = std::get_if<ItemStackNetId>(&shield.mNetIdVariant.get().mVariant.get());
    if (shield.isNull() || !id || id->mRawId != hands.shieldStackId || shield.mStackSize != 1)
        return "invalid_shield_descriptor";
    auto& from = hands.inOffhand ? left : hotbar;
    auto& to = hands.inOffhand ? hotbar : left;
    if (!descriptorMismatch(from.mFromItemDescriptor.get(), shield).empty() || !from.mToItemDescriptor.get().isNull() ||
        !to.mFromItemDescriptor.get().isNull() || !descriptorMismatch(to.mToItemDescriptor.get(), shield).empty())
        return "descriptor_mismatch";
    // The transaction writer must carry the live server ID on both nonempty descriptors.
    from.mFromItemDescriptor.get().mIncludeNetIds = true;
    to.mToItemDescriptor.get().mIncludeNetIds = true;
    auto packet = MinecraftPackets::createPacket(MinecraftPacketIds::InventoryTransaction);
    if (!packet || packet->getId() != MinecraftPacketIds::InventoryTransaction) return "missing_factory";
    auto& transaction = static_cast<InventoryTransactionPacket&>(*packet);
    transaction.mLegacyRequestId.get().mRawId = 0;
    transaction.mLegacySetItemSlots.get().clear();
    transaction.mTransaction = ComplexInventoryTransaction::fromType(
        ComplexInventoryTransaction::Type::NormalTransaction,
        std::get<NormalTransactionData>(transaction.mVariantTransaction.get()).mTransaction.get());
    if (!transaction.mTransaction.get()) return "missing_transaction";
    auto& actions = transaction.mTransaction.get()->mTransaction.get();
    actions.addAction(hotbar);
    actions.addAction(left);
    BinaryStream body;
    packet->write(body);
    auto decoded = MinecraftPackets::createPacket(MinecraftPacketIds::InventoryTransaction);
    if (!decoded || decoded->getId() != MinecraftPacketIds::InventoryTransaction) return "missing_factory";
    ReadOnlyBinaryStream input(std::string_view(body.mBuffer), false);
    if (!decoded->_read(input) || input.mHasOverflowed || input.mReadPointer != body.mBuffer.size())
        return "read_rejected";
    auto const& check = static_cast<InventoryTransactionPacket const&>(*decoded);
    auto const* normal = std::get_if<NormalTransactionData>(&check.mVariantTransaction.get());
    auto const& complex = check.mTransaction.get();
    if (!normal || check.mLegacyRequestId.get().mRawId != 0 || !check.mLegacySetItemSlots.get().empty() ||
        (complex && complex->mType != ComplexInventoryTransaction::Type::NormalTransaction))
        return "unexpected_type";
    const auto compare = [](auto const& restored, InventoryAction const& expected) -> std::string_view {
        const auto found = restored.find(expected.mSource.get());
        if (found == restored.end()) return "container_mismatch";
        if (found->second.size() != 1) return "action_count_mismatch";
        auto const& action = found->second.front();
        if (action.mSlot != expected.mSlot) return "slot_mismatch";
        const auto error = descriptorMismatch(action.mFromItemDescriptor.get(), expected.mFromItemDescriptor.get());
        if (!error.empty()) return error;
        return descriptorMismatch(action.mToItemDescriptor.get(), expected.mToItemDescriptor.get());
    };
    const auto verify = [&](auto const& restored) -> std::string_view {
        if (restored.size() != 2) return "container_count_mismatch";
        if (const auto error = compare(restored, hotbar); !error.empty()) return error;
        return compare(restored, left);
    };
    auto const& variantActions = normal->mTransaction.get().mActions.get();
    if (!variantActions.empty()) {
        if (const auto error = verify(variantActions); !error.empty()) return error;
    }
    if (complex && !complex->mTransaction.get().mActions.get().empty()) {
        if (const auto error = verify(complex->mTransaction.get().mActions.get()); !error.empty()) return error;
    } else if (variantActions.empty()) {
        return "empty_exchange";
    }
    frame.assign(1, static_cast<char>(MinecraftPacketIds::InventoryTransaction));
    frame.append(body.mBuffer);
    return {};
}

} // namespace

namespace native {
bool offhandTrialEnabled() noexcept { return exchangeReady.load(std::memory_order_acquire); }

void checkP2259OffhandExchange(ll::mod::NativeMod& mod) noexcept {
    exchangeReady.store(false, std::memory_order_release);
    if (!DiagnosticRequested("MAGICSTAR_OFFHAND_SWAP_TRIAL")) return;
    try {
        ItemStack shield;
        shield.reinit(std::string_view{"minecraft:shield"}, 1, 0);
        if (shield.isNull()) return;
        shield.serverInitNetId();
        auto const* id = std::get_if<ItemStackNetId>(&shield.mNetIdVariant.get().mVariant.get());
        if (!id || id->mRawId <= 0) return;
        const ItemStack air;
        std::string discarded;
        const auto take = buildExchange(air, shield, {0, 0, id->mRawId, true}, discarded);
        const auto put = buildExchange(shield, air, {0, 4, id->mRawId, false}, discarded);
        mod.getLogger().info("MagicStar offhand_preflight take={} put={}",
                             take.empty() ? "verified" : take, put.empty() ? "verified" : put);
        exchangeReady.store(take.empty() && put.empty(), std::memory_order_release);
    } catch (...) {}
}
} // namespace native

std::optional<P2259OffhandSwap::Hands> MagicStar::CaptureP2259Hands(
    AuthenticatedPlayerIdentity const& identity, SessionIdentity const& connection) noexcept {
    try {
        if (auto* player = activePlayer(identity, connection)) return readHands(*player);
    } catch (...) {}
    return std::nullopt;
}

bool MagicStar::TakeP2259OffhandTransaction(LatestConnectionSelection const& captured, std::string& frame) noexcept {
    try {
        auto selected = captured;
        selected.disposition = LatestStartGameDisposition::Convert;
        const auto current = [&]() -> IngressRecord* {
            auto* record = FindLegacyWorldRecord(selected.connection_identity, selected);
            if (!record || record->protocol != 2259 || record->transport != NetworkIdentifier::Type::NetherNet ||
                !record->startGameForwarded || !record->authenticated_player || !record->startGameRuntimeId ||
                record->authenticated_player->runtime_id != record->startGameRuntimeId ||
                !mSessions.isAuthenticated(record->identity.ownerKey, record->identity.connectionToken, 2259))
                return nullptr;
            return record;
        };
        std::unique_lock lock(mIngressMutex);
        auto* record = current();
        if (!record) return false;
        const auto expected = record->offhandSwap.claim(mLatestPositionTick.load(std::memory_order_relaxed));
        if (!expected) return false;
        const auto identity = *record->authenticated_player;
        const bool levelThread = mLatestLevelThread == std::this_thread::get_id();
        lock.unlock();
        const auto note = [&](std::string_view stage) noexcept {
            static std::atomic<unsigned> count{};
            if (count.load(std::memory_order_relaxed) >= 32 || count.fetch_add(1, std::memory_order_relaxed) >= 32) return;
            try {
                getSelf().getLogger().info("MagicStar offhand_trial sequence={} stage={}", selected.sequence, stage);
            } catch (...) {}
        };
        if (!levelThread) { note("wrong_thread"); return false; }
        auto* player = activePlayer(identity, selected.connection_identity);
        if (!player || readHands(*player) != expected) { note("hands_changed"); return false; }
        std::string transaction;
        const auto error = buildExchange(player->getSelectedItem(), player->getOffhandSlot(), *expected, transaction);
        if (!error.empty()) {
            note(error);
            return false;
        }
        lock.lock();
        record = current();
        if (!record || record->authenticated_player != identity) return false;
        frame.swap(transaction);
        record->offhandSwap.submitted(*expected);
        lock.unlock();
        note("submitted");
        return true;
    } catch (...) {
        return false;
    }
}

void MagicStar::refreshP2259Inventory(SessionIdentity const& connection, std::uint64_t tick) noexcept {
    try {
        std::unique_lock lock(mIngressMutex);
        const auto match = mIngressConnections.findIdentity(connection);
        auto* record = match.record;
        if (!record || record->protocol != 2259 || record->transport != NetworkIdentifier::Type::NetherNet) return;
        const auto runtime = record->offhandSwap.takeRefresh(tick);
        if (!runtime || record->loginState != LatestLoginState::Forwarded || !record->startGameForwarded ||
            !record->authenticated_player || record->authenticated_player->runtime_id != *runtime ||
            record->startGameRuntimeId != *runtime ||
            !mSessions.isAuthenticated(connection.ownerKey, connection.connectionToken, 2259)) return;
        const auto retained = IngressLedger::retain(match.address, *record);
        if (!retained) return;
        const auto identity = *record->authenticated_player;
        lock.unlock();
        // BDS updates the offhand itself but assumes a normal inventory transaction
        // was locally predicted. The 2259 shortcut did not predict its hotbar change.
        if (auto* player = activePlayer(identity, connection)) player->sendInventory(false);
    } catch (...) {}
}

} // namespace magicstar
#endif
