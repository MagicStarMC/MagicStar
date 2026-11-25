#pragma once

#include "MagicStar/PacketAdapters/p2168_inventory.h"

#include <cstddef>
#include <memory>
#include <utility>
#include <variant>
#include <vector>

namespace magicstar {

enum class P2168InventoryDelivery { kImmediate, kDeferred, kRejected };

// The connection owner serializes access and validates the active generation.
template <typename Packet, typename Binding>
class P2168InventoryBootstrap {
public:
    using BindingPtr = std::shared_ptr<const Binding>;
    using Batch = std::vector<std::unique_ptr<Packet>>;
    struct Rejected {};
    struct Published {};
    using RegistrySendStep = std::variant<Rejected, Published, Batch>;

    [[nodiscard]] bool beginRegistrySend() {
        if (mPhase != RegistryPhase::kPending || mBinding) {
            return false;
        }
        mPhase = RegistryPhase::kSending;
        return true;
    }

    [[nodiscard]] P2168InventoryDelivery route(
        packet_adapters::P2168InventoryStatus bootstrapStatus,
        std::unique_ptr<Packet>& packet,
        BindingPtr& binding
    ) {
        using Delivery = P2168InventoryDelivery;
        using Status = packet_adapters::P2168InventoryStatus;
        if (!packet || bootstrapStatus == Status::Malformed || bootstrapStatus == Status::TooLarge) {
            return Delivery::kRejected;
        }
        if (ready()) {
            binding = mBinding;
            return binding ? Delivery::kImmediate : Delivery::kRejected;
        }
        if (mPhase == RegistryPhase::kPending && mPendingPacketCount == 0 && bootstrapStatus == Status::Converted) {
            return Delivery::kImmediate;
        }
        // Include batches being drained so reentrant sends cannot keep registry
        // publication open indefinitely.
        const auto size = packet->body().size();
        if (mPendingPacketCount >= kPendingPacketLimit
            || size > packet_adapters::kP2168InventoryBodyBudget - mPendingBodyBytes) {
            return Delivery::kRejected;
        }
        mPendingInventory.emplace_back(std::move(packet));
        ++mPendingPacketCount;
        mPendingBodyBytes += size;
        return Delivery::kDeferred;
    }

    // The sole sender completes each batch before advancing again.
    [[nodiscard]] RegistrySendStep advanceRegistrySend(BindingPtr const& binding) {
        if (!binding || mPhase != RegistryPhase::kSending || mBinding) {
            return Rejected{};
        }
        if (!mPendingInventory.empty()) {
            return std::exchange(mPendingInventory, Batch{});
        }
        mPendingPacketCount = 0;
        mPendingBodyBytes = 0;
        mBinding = binding;
        mPhase = RegistryPhase::kSent;
        return Published{};
    }

    [[nodiscard]] bool ready() const noexcept { return mPhase == RegistryPhase::kSent; }
    [[nodiscard]] BindingPtr const& binding() const noexcept { return mBinding; }

private:
    enum class RegistryPhase { kPending, kSending, kSent };
    static constexpr std::size_t kPendingPacketLimit = 512;

    RegistryPhase mPhase = RegistryPhase::kPending;
    Batch mPendingInventory;
    std::size_t mPendingPacketCount = 0;
    std::size_t mPendingBodyBytes = 0;
    BindingPtr mBinding;
};

} // namespace magicstar
