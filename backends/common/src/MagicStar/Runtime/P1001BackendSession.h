#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>

#include "MagicStar/PacketAdapters/LoginFrame.h"
#include "MagicStar/PacketAdapters/P1001BackendDispatch.h"

namespace magicstar {

enum class P1001BackendPhase {
  Settings, Login, NativeLogin, NativeHandshake, NativeLoginResult, PackInfo, PackResponse,
  PackStack, PackCompletion, World, Closed,
};

class P1001BackendDeliveryToken {
 public:
  bool operator==(const P1001BackendDeliveryToken&) const = default;

 private:
  friend class P1001BackendSession;
  struct Identity {};
  P1001BackendDeliveryToken(std::uint64_t generation, std::uint32_t packet_id)
      : generation_(generation), packet_id_(packet_id), identity_(std::make_shared<Identity>()) {}

  std::uint64_t generation_;
  std::uint32_t packet_id_;
  std::shared_ptr<const Identity> identity_;
};

struct P1001BackendDelivery {
  std::string body;
  std::optional<P1001BackendDeliveryToken> confirmation;
  std::optional<std::uint64_t> inventory_revision{};
};

// One connection generation owns this model. State is captured and committed
// under its lock. Codecs and native callbacks can reenter without that lock.
class P1001BackendSession {
  using Phase = P1001BackendPhase;
  using Status = packet_adapters::P1001BackendDispatchStatus;
  using WindowType = packet_adapters::P1001ContainerType;
  using StackScope = packet_adapters::P1001StackSlotScope;

 public:
  explicit P1001BackendSession(std::uint64_t generation) : generation_(generation) {}
  P1001BackendSession(const P1001BackendSession&) = delete;
  P1001BackendSession& operator=(const P1001BackendSession&) = delete;

  [[nodiscard]] P1001BackendPhase phase() const {
    std::scoped_lock lock(mutex_);
    return phase_;
  }

  [[nodiscard]] bool confirmSettingsDelivered(std::uint64_t generation) {
    std::scoped_lock lock(mutex_);
    return Advance(generation, Phase::Settings, Phase::Login);
  }
  [[nodiscard]] bool forwardLogin(std::uint64_t generation) {
    std::scoped_lock lock(mutex_);
    return Advance(generation, Phase::Login, Phase::NativeLogin);
  }
  [[nodiscard]] bool observeNativeLoginSuccess(std::uint64_t generation) {
    std::scoped_lock lock(mutex_);
    return !native_control_pending_ && Advance(generation, Phase::NativeLogin, Phase::PackInfo);
  }
  [[nodiscard]] bool close(std::uint64_t generation) {
    std::scoped_lock lock(mutex_);
    if (!Matches(generation)) return false;
    Retire();
    return true;
  }

  [[nodiscard]] bool terrainReady(std::uint64_t generation) const {
    std::scoped_lock lock(mutex_);
    return TerrainReady(generation);
  }
  [[nodiscard]] std::shared_ptr<const packet_adapters::P1001ToP2225ItemBinding> registryBinding(
      std::uint64_t generation) const {
    std::scoped_lock lock(mutex_);
    if (!Matches(generation)) return {};
    return registry_binding_;
  }

  [[nodiscard]] std::uint64_t nativePlayerRuntimeId(std::uint64_t generation) const {
    std::scoped_lock lock(mutex_);
    if (!TerrainReady(generation) || (spawn_ != Spawn::Acknowledged && spawn_ != Spawn::Initialized))
      return 0;
    return start_game_runtime_id_;
  }

  // Call after BDS confirms initialization of this generation's native
  // player. The client's matching acknowledgment alone does not open input.
  [[nodiscard]] bool observeNativePlayerInitialized(std::uint64_t generation, std::uint64_t runtime_id) {
    std::scoped_lock lock(mutex_);
    if (!TerrainReady(generation) || spawn_ != Spawn::Acknowledged || runtime_id != start_game_runtime_id_)
      return false;
    spawn_ = Spawn::Initialized;
    initial_respawn_pending_.reset();
    return true;
  }

  [[nodiscard]] Status prepareNativeControl(std::uint64_t generation, std::uint32_t packet_id,
                                            std::string_view body,
                                            std::optional<P1001BackendDeliveryToken>& confirmation) {
    using packet_adapters::detail::P1001NativeControl;
    P1001NativeControl control{};
    const auto status = packet_adapters::detail::ReadP1001NativeControl(packet_id, body, control);
    if (status != Status::Converted) return status;
    std::scoped_lock lock(mutex_);
    if (!Matches(generation) || native_control_pending_) return Status::Rejected;
    const auto next = NextNativeControlPhase(control);
    if (!next) return Status::Rejected;

    const P1001BackendDeliveryToken token{generation_, packet_id};
    native_control_pending_.emplace(PendingNativeControl{token, phase_, *next});
    confirmation = token;
    return Status::Converted;
  }

  [[nodiscard]] Status forwardNativeBootstrapPrimaryFrame(
      std::uint64_t generation, std::string& frame, const std::function<bool()>& can_commit) {
    using namespace packet_adapters;
    using namespace p1001_backend;
    if (!can_commit) return Status::Rejected;
    if (frame.size() > kPrimaryIngressFrameBudget) return Status::TooLarge;
    const auto header = detail::ReadP1001PrimaryIngressHeader(frame);
    if (!header) return Status::Malformed;
    LoginPrefix login{LoginFrameStatus::Unrelated};
    if (header->packet_id == kLogin) {
      login = InspectLoginPrefix(frame, kClientProtocol);
      if (login.status == LoginFrameStatus::CapacityExceeded) return Status::TooLarge;
      if (login.status != LoginFrameStatus::Ready ||
          frame.size() == login.protocol_offset + sizeof(std::uint32_t) + 1) return Status::Malformed;
    } else if (header->packet_id != kClientHandshake) {
      return Status::Rejected;
    } else if (header->body_offset != frame.size()) {
      return Status::Malformed;
    }
    const auto expected = header->packet_id == kLogin ? Phase::Login : Phase::NativeHandshake;
    const auto next = header->packet_id == kLogin ? Phase::NativeLogin : Phase::NativeLoginResult;
    {
      std::scoped_lock lock(mutex_);
      if (!Matches(generation) || phase_ != expected || native_control_pending_) return Status::Rejected;
    }
    if (!can_commit()) return Status::Rejected;
    std::scoped_lock lock(mutex_);
    if (native_control_pending_ || !Advance(generation, expected, next)) return Status::Rejected;
    if (header->packet_id == kLogin) SharedWriteLoginProtocolVersion(frame, login, kBackendProtocol);
    return Status::Converted;
  }

  // Cheap preflight before asking a native packet to serialize. prepareEgress
  // still rechecks the generation and phase before and after the conversion.
  [[nodiscard]] bool mayPrepareEgress(std::uint64_t generation, std::uint32_t packet_id) const {
    std::scoped_lock lock(mutex_);
    return Matches(generation) && AllowsEgress(packet_id);
  }

  template <class ProjectBlock>
  [[nodiscard]] packet_adapters::P1001BackendDispatchStatus prepareEgress(
      std::uint64_t generation, std::uint32_t packet_id, std::string_view body,
      const packet_adapters::P1001ReferenceWorldAssets& assets, ProjectBlock&& project_block,
      P1001BackendDelivery& output) {
    using namespace packet_adapters;
    using namespace packet_adapters::p1001_backend;
    std::unique_lock lock(mutex_);
    if (!Matches(generation) || !AllowsEgress(packet_id)) return Status::Rejected;
    auto* pending = packet_id == kMovePlayer ? nullptr : PendingSlot(packet_id);
    if (pending && *pending) return Status::Rejected;

    // Final slot updates and stack feedback can precede the native close acknowledgment.
    const auto stack_scope = DeliveredStackScope();
    const auto inventory_revision = inventory_revision_;
    const bool inventory_payload =
        packet_id == kInventoryContent || packet_id == kInventorySlot || packet_id == kItemStackResponse;
    const auto binding = registry_binding_;
    lock.unlock();

    P1001PreparedBackendEgress prepared;
    const auto status = DispatchP1001ReferenceToP2225(
        packet_id, body, assets, std::forward<ProjectBlock>(project_block), prepared, binding.get(),
        stack_scope);
    if (status != Status::Converted) return status;

    lock.lock();
    if (packet_id == kMovePlayer && prepared.repositioned_player != 0 &&
        prepared.repositioned_player == start_game_runtime_id_) {
      pending = &mining_reset_pending_;
    }
    if (!Matches(generation) || !AllowsEgress(packet_id) || (pending && *pending)) return Status::Rejected;
    if ((inventory_payload || pending == &inventory_window_pending_) &&
        inventory_revision != inventory_revision_) return Status::Rejected;
    if (packet_id == kRespawn && prepared.initial_respawn_runtime_id != start_game_runtime_id_)
      return Status::Rejected;
    if (prepared.container_open &&
        (prepared.container_open->type != inventory_type_ ||
         (IsP1001WorldContainer(inventory_type_) &&
          prepared.container_open->coordinates != expected_container_position_))) {
      return Status::Rejected;
    }
    if (prepared.container_close && !AcceptsNativeClose(*prepared.container_close)) return Status::Rejected;
    if (prepared.inventory_update && !AcceptsInventoryUpdate(packet_id, *prepared.inventory_update)) {
      return Status::Rejected;
    }
    if (prepared.roster_player && !HasDeliveredPlayer(*prepared.roster_player)) return Status::Rejected;
    if (prepared.player_roster && prepared.player_roster->action == P1001PlayerRosterAction::Add) {
      auto total = player_roster_.size();
      for (const auto& uuid : prepared.player_roster->entries) {
        if (!player_roster_.contains(uuid)) ++total;
      }
      if (total > kP1001RosterLimit) return Status::Unsupported;
    }

    P1001BackendDelivery delivery{std::move(prepared.body), std::nullopt};
    if (inventory_payload) delivery.inventory_revision = inventory_revision;
    if (pending) {
      delivery.confirmation = P1001BackendDeliveryToken{generation_, packet_id};
      pending->emplace(PendingDelivery{*delivery.confirmation, std::move(prepared.registry_binding),
                                       prepared.start_game_runtime_id,
                                       prepared.container_open ? prepared.container_open->window : std::uint8_t{0},
                                       std::move(prepared.player_roster), std::move(prepared.creative_catalog),
                                       std::move(prepared.workbench_catalog)});
      if (packet_id == kPackInfo) {
        const auto info = ReadResourcePacksInfo(delivery.body);
        (*pending)->empty_optional_offer = info && info->pack_count == 0 && info->body.front() == '\0';
      }
      if (packet_id == kContainerClose) ++inventory_revision_;
      if (packet_id == kMovePlayer) ++mining_revision_;
    }
    output = std::move(delivery);
    return Status::Converted;
  }

  [[nodiscard]] bool isEgressCurrent(std::uint64_t generation, std::uint32_t packet_id,
                                     const P1001BackendDelivery& delivery) {
    std::scoped_lock lock(mutex_);
    if (!Matches(generation) || !AllowsEgress(packet_id)) return false;
    if (delivery.inventory_revision && delivery.inventory_revision != inventory_revision_) return false;
    return !delivery.confirmation ||
           (delivery.confirmation->packet_id_ == packet_id && MatchPending(*delivery.confirmation));
  }

  [[nodiscard]] bool confirmEgress(P1001BackendDeliveryToken token) {
    using packet_adapters::P1001PlayerRosterAction;
    using namespace packet_adapters::p1001_backend;
    std::scoped_lock lock(mutex_);
    if (native_control_pending_ && native_control_pending_->token == token) {
      if (!Matches(token.generation_) || phase_ != native_control_pending_->previous) return false;
      const auto next = native_control_pending_->next;
      native_control_pending_.reset();
      if (next == Phase::Closed) Retire();
      else phase_ = next;
      return true;
    }
    auto* pending = MatchPending(token);
    if (!pending) return false;
    switch (token.packet_id_) {
      case kPackInfo:
        empty_optional_offer_ = (*pending)->empty_optional_offer;
        phase_ = Phase::PackResponse;
        break;
      case kPackStack: phase_ = Phase::PackCompletion; break;
      case kStartGame: start_game_runtime_id_ = (*pending)->start_game_runtime_id; break;
      case kItemRegistry: registry_binding_ = std::move((*pending)->registry_binding); break;
      case kCreativeContent: creative_catalog_ = std::move((*pending)->creative_catalog); break;
      case kCraftingData: workbench_catalog_ = std::move((*pending)->workbench_catalog); break;
      case kMovePlayer:
        mining_progress_.reset();
        ++mining_revision_;
        break;
      case kPlayStatus: spawn_ = Spawn::Delivered; break;
      case kRespawn: initial_respawn_ = InitialRespawn::ReadyDelivered; break;
      case kContainerOpen:
        inventory_window_ = (*pending)->opened_inventory_window;
        inventory_phase_ = InventoryPhase::Open;
        expected_container_position_.reset();
        ++inventory_revision_;
        break;
      case kContainerClose:
        ClearInventoryWindow();
        break;
      case kPlayerList: {
        auto& update = *(*pending)->player_roster;
        if (update.action == P1001PlayerRosterAction::Add) {
          player_roster_.merge(update.entries);
        } else {
          for (const auto& uuid : update.entries) player_roster_.erase(uuid);
        }
        break;
      }
    }
    pending->reset();
    return true;
  }

  [[nodiscard]] bool cancelEgress(P1001BackendDeliveryToken token) {
    using namespace packet_adapters::p1001_backend;
    std::scoped_lock lock(mutex_);
    if (native_control_pending_ && native_control_pending_->token == token) {
      native_control_pending_.reset();
      return true;
    }
    auto* pending = MatchPending(token);
    if (!pending) return false;
    if (token.packet_id_ == kContainerClose) ++inventory_revision_;
    if (token.packet_id_ == kMovePlayer) ++mining_revision_;
    pending->reset();
    return true;
  }

  [[nodiscard]] packet_adapters::P1001BackendDispatchStatus forwardIngress(
      std::uint64_t generation, std::uint32_t packet_id, std::string_view body, std::string& output,
      packet_adapters::P1001BackendItemResolver resolve_item = nullptr,
      const packet_adapters::P1001LoadedContainerLookup& lookup_container = {},
      const packet_adapters::P1001ExactBlockProjection* exact_blocks = nullptr,
      const packet_adapters::P1001LoadedBlockLookup& lookup_block = {}) {
    return ForwardIngress(generation, packet_id, body, {}, output, resolve_item, {}, lookup_container,
                          exact_blocks, lookup_block);
  }

  [[nodiscard]] packet_adapters::P1001BackendDispatchStatus forwardPrimaryIngressFrame(
      std::uint64_t generation, std::string_view frame, std::string& output,
      packet_adapters::P1001BackendItemResolver resolve_item, const std::function<bool()>& can_commit,
      const packet_adapters::P1001LoadedContainerLookup& lookup_container = {},
      const packet_adapters::P1001ExactBlockProjection* exact_blocks = nullptr,
      const packet_adapters::P1001LoadedBlockLookup& lookup_block = {}) {
    using namespace packet_adapters;
    using namespace packet_adapters::p1001_backend;
    {
      std::scoped_lock lock(mutex_);
      if (!Matches(generation) || !can_commit) return Status::Rejected;
    }
    if (frame.size() > kPrimaryIngressFrameBudget) return Status::TooLarge;
    const auto header = detail::ReadP1001PrimaryIngressHeader(frame);
    if (!header) return Status::Malformed;
    return ForwardIngress(generation, header->packet_id, frame.substr(header->body_offset),
                          frame.substr(0, header->body_offset), output, resolve_item, can_commit, lookup_container,
                          exact_blocks, lookup_block);
  }

 private:
  enum class Spawn { AwaitingDelivery, Delivered, Acknowledged, Initialized };
  enum class InitialRespawn { AwaitingReady, ReadyDelivered, Acknowledged };
  enum class InventoryPhase { Closed, Requested, Open, Closing };

  [[nodiscard]] bool CanRequestInventoryWindow() const {
    return !inventory_window_pending_ &&
           (inventory_phase_ == InventoryPhase::Closed || inventory_phase_ == InventoryPhase::Requested);
  }

  void RequestInventoryWindow(WindowType type, std::optional<packet_adapters::P1001BlockPosition> position = {}) {
    inventory_type_ = type;
    inventory_phase_ = InventoryPhase::Requested;
    expected_container_position_ = position;
    ++inventory_revision_;
  }

  void ClearInventoryWindow() {
    inventory_type_ = WindowType::None;
    inventory_phase_ = InventoryPhase::Closed;
    inventory_window_ = 0;
    expected_container_position_.reset();
    ++inventory_revision_;
  }

  [[nodiscard]] StackScope DeliveredStackScope() const {
    if (inventory_window_ == 0) return StackScope::PlayerInventory;
    switch (inventory_type_) {
      case WindowType::Chest: return StackScope::OpenWorldChest;
      case WindowType::Workbench: return StackScope::OpenWorkbench;
      case WindowType::Personal: return StackScope::OpenPersonalInventory;
      default: return StackScope::PlayerInventory;
    }
  }

  [[nodiscard]] bool AcceptsNativeClose(const packet_adapters::P1001ContainerClosing& close) const {
    if (close.window != inventory_window_) return false;
    if (close.server_initiated) {
      return IsP1001WorldContainer(inventory_type_) &&
             (close.type == WindowType::None || close.type == inventory_type_);
    }
    return inventory_phase_ == InventoryPhase::Closing && close.type == WindowType::None;
  }

  [[nodiscard]] bool AcceptsInventoryUpdate(
      std::uint32_t packet_id, const packet_adapters::P1001InventoryUpdateAddress& address) const {
    using packet_adapters::p1001_backend::kInventoryContent;
    constexpr std::uint32_t kUiWindow = 124;
    constexpr auto kWorkbenchGrid = packet_adapters::detail::kP1001WorkbenchGridContainer;
    if (address.selector == kWorkbenchGrid && inventory_type_ != WindowType::Personal) {
      return inventory_type_ == WindowType::Workbench && inventory_window_ != 0 &&
             !inventory_window_pending_ && !address.dynamic &&
             (address.window == inventory_window_ || address.window == kUiWindow) &&
             (packet_id == kInventoryContent ? address.slots_or_index != 0 && address.slots_or_index <= 9
                                             : address.slots_or_index == packet_adapters::detail::kP1001WorkbenchInputSlot);
    }
    if (address.window < 1 || address.window > 100) return true;
    // Allocated non-chest windows keep their existing named-container routes.
    // Selector zero, or a slot with no selector, needs a delivered window.
    if (address.window != inventory_window_) return address.selector && *address.selector != 0;
    if (inventory_type_ == WindowType::Personal) return true;
    if (inventory_type_ == WindowType::Workbench) return false;
    if (inventory_window_pending_ || address.dynamic || (address.selector && *address.selector != 0)) return false;
    return packet_id == kInventoryContent ? address.selector == 0 && address.slots_or_index == 27
                                         : address.slots_or_index < 27;
  }

  [[nodiscard]] bool AllowsIngress(std::uint32_t packet_id) const {
    using namespace packet_adapters;
    using namespace p1001_backend;
    switch (packet_id) {
      case kNetworkStackLatency: return phase_ == Phase::World;
      case kPackResponse:
        return phase_ == Phase::PackResponse || phase_ == Phase::PackStack || phase_ == Phase::PackCompletion;
      case kClientCacheStatus:
      case kResourcePacksReadyForValidation:
      case kServerboundLoadingScreen:
        return AllowsInitialControl(packet_id);
      case kRequestChunkRadiusPacket:
      case kSubChunkRequest:
        return TerrainReady(generation_);
      case kRespawn:
        return spawn_ != Spawn::Initialized && initial_respawn_ == InitialRespawn::ReadyDelivered;
      case kSetLocalPlayerAsInitialized:
        return spawn_ == Spawn::Delivered;
      case kPlayerAuthInput:
      case kCommandRequest:
      case kItemStackRequest:
      case kInventoryTransaction:
      case kMobEquipment:
        return spawn_ == Spawn::Initialized;
      case kInteract:
        return spawn_ == Spawn::Initialized && CanRequestInventoryWindow();
      case kContainerClose:
        return inventory_phase_ == InventoryPhase::Open && !inventory_window_pending_;
      default:
        return false;
    }
  }

  [[nodiscard]] Status ForwardIngress(
      std::uint64_t generation, std::uint32_t packet_id, std::string_view body, std::string_view frame_header,
      std::string& output, packet_adapters::P1001BackendItemResolver resolve_item,
      const std::function<bool()>& can_commit, const packet_adapters::P1001LoadedContainerLookup& lookup_container,
      const packet_adapters::P1001ExactBlockProjection* exact_blocks,
      const packet_adapters::P1001LoadedBlockLookup& lookup_block) {
    using namespace packet_adapters;
    using namespace p1001_backend;
    std::unique_lock lock(mutex_);
    if (!Matches(generation) || !AllowsIngress(packet_id)) return Status::Rejected;
    const auto stack_scope = inventory_phase_ == InventoryPhase::Open && !inventory_window_pending_
                                 ? DeliveredStackScope() : StackScope::PlayerInventory;
    const bool can_lookup_container = CanRequestInventoryWindow();
    const auto inventory_revision = inventory_revision_;
    const auto runtime_id = start_game_runtime_id_;
    const auto binding = registry_binding_;
    const auto creative_catalog = packet_id == kItemStackRequest && !creative_pending_ ? creative_catalog_ : nullptr;
    const auto workbench_catalog =
        packet_id == kItemStackRequest && !workbench_pending_ ? workbench_catalog_ : nullptr;
    const auto mining_revision = mining_revision_;
    const auto previous_mining =
        packet_id == kPlayerAuthInput && !mining_reset_pending_ ? mining_progress_ : std::nullopt;
    lock.unlock();

    P1001PreparedBackendIngress prepared;
    const P1001LoadedContainerLookup no_container;
    const auto status = DispatchP2225ToP1001Reference(
        packet_id, body, prepared, runtime_id, stack_scope, {binding.get(), resolve_item, exact_blocks},
        can_lookup_container ? lookup_container : no_container, lookup_block, creative_catalog.get(),
        workbench_catalog.get(), previous_mining);
    if (status != Status::Converted) return status;
    if (!frame_header.empty()) {
      if (prepared.body.size() > kPrimaryIngressFrameBudget - frame_header.size()) return Status::TooLarge;
      prepared.body.insert(0, frame_header);
    }
    if (can_commit && !can_commit()) return Status::Rejected;

    lock.lock();
    if (!Matches(generation) || !AllowsIngress(packet_id)) return Status::Rejected;
    if ((packet_id == kPlayerAuthInput || packet_id == kItemStackRequest || packet_id == kInteract ||
         prepared.container_close || prepared.world_container_open) && inventory_revision != inventory_revision_) {
      return Status::Rejected;
    }
    if (prepared.creative_take && (creative_pending_ || creative_catalog != creative_catalog_))
      return Status::Rejected;
    if (prepared.workbench_craft && (workbench_pending_ || workbench_catalog != workbench_catalog_))
      return Status::Rejected;
    if (prepared.mining_update && (mining_reset_pending_ || mining_revision != mining_revision_))
      return Status::Rejected;
    if (prepared.world_container_open && !CanRequestInventoryWindow()) return Status::Rejected;
    if ((packet_id == kSetLocalPlayerAsInitialized || packet_id == kRespawn) &&
        prepared.local_player_runtime_id != start_game_runtime_id_) return Status::Rejected;
    if (IsInitialIngressControl(packet_id) && !CommitInitialControl(packet_id, prepared.initial_loading_event))
      return Status::Rejected;
    if (prepared.pack_response) {
      switch (*prepared.pack_response) {
        case P1001VanillaPackResponse::Refused:
          Retire();
          break;
        case P1001VanillaPackResponse::AllPacksDownloaded:
          if (!Advance(generation, Phase::PackResponse, Phase::PackStack)) return Status::Rejected;
          break;
        case P1001VanillaPackResponse::Completed:
          // A 2225 client may complete an empty optional offer immediately.
          // Only a confirmed Info delivery enables that variant. BDS still
          // receives the converted completion and owns the actual world start.
          if (!Advance(generation, Phase::PackCompletion, Phase::World) &&
              !(empty_optional_offer_ && Advance(generation, Phase::PackResponse, Phase::World)))
            return Status::Rejected;
          break;
      }
    }
    if (packet_id == kSetLocalPlayerAsInitialized) spawn_ = Spawn::Acknowledged;
    if (packet_id == kRespawn) initial_respawn_ = InitialRespawn::Acknowledged;
    if (packet_id == kInteract) RequestInventoryWindow(WindowType::Personal);
    if (prepared.world_container_open) {
      RequestInventoryWindow(prepared.world_container_open->type, prepared.world_container_open->coordinates);
    }
    if (prepared.container_close) {
      const auto& close = *prepared.container_close;
      if (close.window != inventory_window_ || close.type != inventory_type_) return Status::Rejected;
      inventory_phase_ = InventoryPhase::Closing;
      ++inventory_revision_;
    }
    if (prepared.mining_update) {
      mining_progress_ = std::move(prepared.mining_update);
      ++mining_revision_;
    }
    output.swap(prepared.body);
    return Status::Converted;
  }

  struct PendingDelivery {
    P1001BackendDeliveryToken token;
    std::shared_ptr<const packet_adapters::P1001ToP2225ItemBinding> registry_binding;
    std::uint64_t start_game_runtime_id;
    std::uint8_t opened_inventory_window;
    std::optional<packet_adapters::P1001PlayerRosterUpdate> player_roster;
    std::shared_ptr<const packet_adapters::P1001CreativeCatalog> creative_catalog;
    std::shared_ptr<const packet_adapters::P1001WorkbenchCatalog> workbench_catalog;
    bool empty_optional_offer = false;
  };

  struct PendingNativeControl {
    P1001BackendDeliveryToken token;
    Phase previous;
    Phase next;
  };

  [[nodiscard]] std::optional<Phase> NextNativeControlPhase(
      packet_adapters::detail::P1001NativeControl control) const {
    using Control = packet_adapters::detail::P1001NativeControl;
    switch (control) {
      case Control::Disconnect: return Phase::Closed;
      case Control::Settings:
        if (phase_ == Phase::Settings) return Phase::Login;
        break;
      case Control::Challenge:
        if (phase_ == Phase::NativeLogin) return Phase::NativeHandshake;
        break;
      case Control::LoginSuccess:
        if (phase_ == Phase::NativeLogin || phase_ == Phase::NativeLoginResult) return Phase::PackInfo;
        break;
      case Control::LoginFailure:
        if (phase_ >= Phase::NativeLogin && phase_ <= Phase::NativeLoginResult) return Phase::Closed;
        break;
    }
    return std::nullopt;
  }

  [[nodiscard]] bool HasDeliveredPlayer(const packet_adapters::P1001PlayerUuid& uuid) const {
    using packet_adapters::P1001PlayerRosterAction;
    if (!player_roster_.contains(uuid)) return false;
    // A synchronous send can reenter before the roster removal is confirmed.
    if (!roster_pending_) return true;
    const auto& update = *roster_pending_->player_roster;
    return update.action != P1001PlayerRosterAction::Remove || !update.entries.contains(uuid);
  }

  [[nodiscard]] bool AllowsInitialControl(std::uint32_t packet_id) const {
    using namespace packet_adapters::p1001_backend;
    switch (packet_id) {
      case kClientCacheStatus:
        return !cache_status_forwarded_ && phase_ >= Phase::PackInfo && phase_ <= Phase::World &&
               start_game_runtime_id_ == 0;
      case kResourcePacksReadyForValidation:
        return !pack_validation_forwarded_ && phase_ >= Phase::PackResponse && phase_ <= Phase::World &&
               start_game_runtime_id_ == 0;
      case kServerboundLoadingScreen:
        return phase_ == Phase::World && start_game_runtime_id_ != 0 &&
               initial_loading_event_ != packet_adapters::P1001InitialLoadingEvent::End;
      default: return false;
    }
  }

  [[nodiscard]] bool CommitInitialControl(
      std::uint32_t packet_id, std::optional<packet_adapters::P1001InitialLoadingEvent> event) {
    using namespace packet_adapters::p1001_backend;
    if (packet_id == kClientCacheStatus) {
      cache_status_forwarded_ = true;
    } else if (packet_id == kResourcePacksReadyForValidation) {
      pack_validation_forwarded_ = true;
    } else {
      if (initial_loading_event_ == event) return false;
      initial_loading_event_ = event;
    }
    return true;
  }

  [[nodiscard]] bool Matches(std::uint64_t generation) const {
    return generation != 0 && generation == generation_ && phase_ != Phase::Closed;
  }
  [[nodiscard]] bool TerrainReady(std::uint64_t generation) const {
    return Matches(generation) && phase_ == Phase::World && start_game_runtime_id_ != 0 && registry_binding_;
  }
  void Retire() {
    phase_ = Phase::Closed;
    empty_optional_offer_ = false;
    native_control_pending_.reset();
    pack_pending_.reset();
    start_game_pending_.reset();
    registry_pending_.reset();
    spawn_pending_.reset();
    initial_respawn_pending_.reset();
    inventory_window_pending_.reset();
    roster_pending_.reset();
    creative_pending_.reset();
    creative_catalog_.reset();
    workbench_pending_.reset();
    workbench_catalog_.reset();
    mining_reset_pending_.reset();
    mining_progress_.reset();
    player_roster_.clear();
    ClearInventoryWindow();
    start_game_runtime_id_ = 0;
    registry_binding_.reset();
  }
  [[nodiscard]] bool Advance(std::uint64_t generation, Phase expected, Phase next) {
    if (!Matches(generation) || phase_ != expected) return false;
    phase_ = next;
    return true;
  }
  [[nodiscard]] bool AllowsEgress(std::uint32_t packet_id) const {
    using namespace packet_adapters;
    using namespace packet_adapters::p1001_backend;
    switch (packet_id) {
      case kPlayStatus: return TerrainReady(generation_) && spawn_ == Spawn::AwaitingDelivery;
      case kRespawn:
        return phase_ == Phase::World && start_game_runtime_id_ != 0 && spawn_ != Spawn::Initialized &&
               initial_respawn_ == InitialRespawn::AwaitingReady;
      case kPackInfo: return phase_ == Phase::PackInfo;
      case kPackStack: return phase_ == Phase::PackStack;
      case kStartGame: return phase_ == Phase::World && start_game_runtime_id_ == 0;
      case kItemRegistry: return phase_ == Phase::World && !registry_binding_;
      case kNetworkStackLatency:
      case kDimensionData: return phase_ == Phase::World;
      case kContainerOpen: return inventory_phase_ == InventoryPhase::Requested;
      case kContainerClose:
        return inventory_phase_ == InventoryPhase::Closing ||
               (inventory_phase_ == InventoryPhase::Open && IsP1001WorldContainer(inventory_type_));
      case kInventoryTransaction:
      case kCommandOutput:
      case kItemStackResponse: return spawn_ == Spawn::Initialized;
      case kSetCommandsEnabled:
      case kAvailableCommands:
      case kAvailableActorIdentifiers:
      case kBiomeDefinitionList:
      case kAddActor:
      case kRemoveActor:
      case kMoveAbsoluteActor:
      case kSetActorData:
      case kMoveDeltaActor:
      case kMovePlayer:
      case kCorrectPlayerMovePrediction:
      case kPlayerList:
      case kPlayerSkin:
      case kUpdateAttributes:
      case kSetHealth: return phase_ == Phase::World && start_game_runtime_id_ != 0;
      case kMobEquipment:
      case kAddPlayer:
      case kAddItemActor:
      case kTakeItemActor:
      case kInventoryContent:
      case kInventorySlot:
      case kCraftingData:
      case kCreativeContent:
      case kChunkRadiusUpdatedPacket:
      case kNetworkChunkPublisherUpdatePacket:
      case kUpdateBlockPacket:
      case kUpdateBlockSyncedPacket:
      case kUpdateSubChunkBlocksPacket:
      case kLevelChunk:
      case kSubChunk: return TerrainReady(generation_);
      default: return false;
    }
  }
  [[nodiscard]] std::optional<PendingDelivery>* PendingSlot(std::uint32_t packet_id) {
    using namespace packet_adapters::p1001_backend;
    switch (packet_id) {
      case kPackInfo:
      case kPackStack: return &pack_pending_;
      case kStartGame: return &start_game_pending_;
      case kItemRegistry: return &registry_pending_;
      case kPlayStatus: return &spawn_pending_;
      case kRespawn: return &initial_respawn_pending_;
      case kContainerOpen:
      case kContainerClose: return &inventory_window_pending_;
      case kPlayerList: return &roster_pending_;
      case kCreativeContent: return &creative_pending_;
      case kCraftingData: return &workbench_pending_;
      case kMovePlayer: return &mining_reset_pending_;
      default: return nullptr;
    }
  }
  [[nodiscard]] std::optional<PendingDelivery>* MatchPending(P1001BackendDeliveryToken token) {
    if (!Matches(token.generation_)) return nullptr;
    auto* pending = PendingSlot(token.packet_id_);
    if (!pending || !*pending || (*pending)->token != token) return nullptr;
    return pending;
  }

  const std::uint64_t generation_;
  mutable std::mutex mutex_;
  Phase phase_ = Phase::Settings;
  Spawn spawn_ = Spawn::AwaitingDelivery;
  InitialRespawn initial_respawn_ = InitialRespawn::AwaitingReady;
  bool cache_status_forwarded_ = false;
  bool pack_validation_forwarded_ = false;
  bool empty_optional_offer_ = false;
  std::optional<packet_adapters::P1001InitialLoadingEvent> initial_loading_event_;
  std::optional<PendingNativeControl> native_control_pending_;
  std::optional<PendingDelivery> pack_pending_;
  std::optional<PendingDelivery> start_game_pending_;
  std::optional<PendingDelivery> registry_pending_;
  std::optional<PendingDelivery> spawn_pending_;
  std::optional<PendingDelivery> initial_respawn_pending_;
  std::optional<PendingDelivery> inventory_window_pending_;
  std::optional<PendingDelivery> roster_pending_;
  std::optional<PendingDelivery> creative_pending_;
  std::optional<PendingDelivery> workbench_pending_;
  std::set<packet_adapters::P1001PlayerUuid> player_roster_;
  std::shared_ptr<const packet_adapters::P1001CreativeCatalog> creative_catalog_;
  std::shared_ptr<const packet_adapters::P1001WorkbenchCatalog> workbench_catalog_;
  std::optional<PendingDelivery> mining_reset_pending_;
  std::optional<packet_adapters::P1001MiningProgress> mining_progress_;
  std::uint64_t mining_revision_ = 0;
  InventoryPhase inventory_phase_ = InventoryPhase::Closed;
  WindowType inventory_type_ = WindowType::None;
  std::uint8_t inventory_window_ = 0;
  std::uint64_t inventory_revision_ = 0;
  std::optional<packet_adapters::P1001BlockPosition> expected_container_position_;
  std::uint64_t start_game_runtime_id_ = 0;
  std::shared_ptr<const packet_adapters::P1001ToP2225ItemBinding> registry_binding_;
};

}  // namespace magicstar
