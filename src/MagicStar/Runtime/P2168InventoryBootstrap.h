#pragma once

#include "MagicStar/PacketAdapters/P2168/P2168Inventory.h"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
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

    // An owned attempt is scoped to this record AND its retained ingress
    // generation. A fresh ticket prevents a delayed caller with the same route
    // snapshot from changing a later attempt. All transitions are serialized.
    enum class RegistrySendTicket : std::uint64_t {};

    [[nodiscard]] std::optional<RegistrySendTicket> beginOwnedRegistrySend() noexcept {
        if (mPhase != RegistryPhase::kPending || mBinding ||
            mLastRegistrySendTicket == std::numeric_limits<std::uint64_t>::max()) {
            return std::nullopt;
        }
        mPhase = RegistryPhase::kReserved;
        return static_cast<RegistrySendTicket>(++mLastRegistrySendTicket);
    }

    [[nodiscard]] bool abortOwnedRegistrySend(RegistrySendTicket ticket) noexcept {
        if (!ownsRegistrySend(ticket, RegistryPhase::kReserved)) return false;
        // No native send or drain was allowed in this phase. Keep the FIFO,
        // counters and ticket intact, including arrivals during reservation.
        mPhase = RegistryPhase::kPending;
        return true;
    }

    // Mark immediately BEFORE invoking the native function, after obtaining the
    // packet and checking its recipient. An exception cannot undo this mark.
    [[nodiscard]] bool markOwnedRegistryNativeCallStarted(RegistrySendTicket ticket) noexcept {
        if (!ownsRegistrySend(ticket, RegistryPhase::kReserved)) return false;
        mPhase = RegistryPhase::kNativeCallStarted;
        return true;
    }

    // The caller must only acknowledge normal return. This acknowledges an
    // invocation, not network delivery; uncertainty never enables replay.
    [[nodiscard]] bool markOwnedRegistryNativeCallReturned(RegistrySendTicket ticket) noexcept {
        if (!ownsRegistrySend(ticket, RegistryPhase::kNativeCallStarted)) return false;
        mPhase = RegistryPhase::kDraining;
        return true;
    }

    [[nodiscard]] bool isOwnedRegistryDraining(RegistrySendTicket ticket) const noexcept {
        return ownsRegistrySend(ticket, RegistryPhase::kDraining);
    }

    [[nodiscard]] RegistrySendStep advanceOwnedRegistrySend(RegistrySendTicket ticket, BindingPtr const& binding) {
        if (!isOwnedRegistryDraining(ticket)) return Rejected{};
        return drainRegistrySend(binding);
    }

    // A native call or detached batch cannot be rolled back. The caller must
    // discard any detached batch; only this record's retained packets live here.
    [[nodiscard]] bool abandonOwnedRegistrySend(RegistrySendTicket ticket) noexcept {
        if (!ownsRegistrySend(ticket, RegistryPhase::kNativeCallStarted) &&
            !ownsRegistrySend(ticket, RegistryPhase::kDraining)) {
            return false;
        }
        abandonRegistry();
        return true;
    }

    // A caller which has proved an invalid first directory and witnessed
    // this exact generation may abandon only the unsent Pending state.
    // In-flight, already published, and previously failed attempts are untouched.
    [[nodiscard]] bool failPendingRegistry() noexcept {
        if (mPhase != RegistryPhase::kPending || mBinding) return false;
        abandonRegistry();
        return true;
    }

    [[nodiscard]] bool registryAbandoned() const noexcept {
        return mPhase == RegistryPhase::kAbandoned;
    }

    template <typename Status>
    [[nodiscard]] P2168InventoryDelivery route(
        Status bootstrapStatus,
        std::unique_ptr<Packet>& packet,
        BindingPtr& binding
    ) {
        using Delivery = P2168InventoryDelivery;
        if (mPhase == RegistryPhase::kAbandoned ||
            !packet || bootstrapStatus == Status::Malformed || bootstrapStatus == Status::TooLarge) {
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
        if (mPhase != RegistryPhase::kSending) return Rejected{};
        return drainRegistrySend(binding);
    }

    [[nodiscard]] bool ready() const noexcept { return mPhase == RegistryPhase::kSent; }
    [[nodiscard]] BindingPtr const& binding() const noexcept { return mBinding; }

private:
    enum class RegistryPhase { kPending, kSending, kReserved, kNativeCallStarted, kDraining, kSent, kAbandoned };
    static constexpr std::size_t kPendingPacketLimit = 512;

    void abandonRegistry() noexcept {
        mPhase = RegistryPhase::kAbandoned;
        Batch{}.swap(mPendingInventory);
        mPendingPacketCount = 0;
        mPendingBodyBytes = 0;
    }

    [[nodiscard]] bool ownsRegistrySend(RegistrySendTicket ticket, RegistryPhase phase) const noexcept {
        return mPhase == phase && mLastRegistrySendTicket == static_cast<std::uint64_t>(ticket);
    }

    [[nodiscard]] RegistrySendStep drainRegistrySend(BindingPtr const& binding) {
        if (!binding || mBinding) return Rejected{};
        if (!mPendingInventory.empty()) {
            return std::exchange(mPendingInventory, Batch{});
        }
        mPendingPacketCount = 0;
        mPendingBodyBytes = 0;
        mBinding = binding;
        mPhase = RegistryPhase::kSent;
        return Published{};
    }

    RegistryPhase mPhase = RegistryPhase::kPending;
    std::uint64_t mLastRegistrySendTicket = 0;
    Batch mPendingInventory;
    std::size_t mPendingPacketCount = 0;
    std::size_t mPendingBodyBytes = 0;
    BindingPtr mBinding;
};

} // namespace magicstar
