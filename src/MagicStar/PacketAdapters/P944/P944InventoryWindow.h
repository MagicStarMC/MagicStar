#pragma once

#include "MagicStar/Common/PacketCursor.h"
#include "MagicStar/PacketAdapters/P2225/P2225ContainerNameReader.h"
#include "MagicStar/PacketAdapters/P944/P944Item.h"
#include "MagicStar/PacketAdapters/P944/P944MountWindow.h"

namespace magicstar::packet_adapters {

// Each ContainerOpen or UpdateEquip starts a new window, even if BDS reuses
// the same numeric ID. Keep no borrowed fields from the opening packet.
class P944InventoryWindow {
 public:
  P944InventoryWindow() = default;
  explicit P944InventoryWindow(P944MountWindow mount) : mount_(mount), id_(mount.id()) {}

  [[nodiscard]] static P944InventoryWindow Open(std::string_view body) {
    detail::StartGameCursor cursor(body);
    const auto id = cursor.byte();
    const auto type = cursor.byte();
    cursor.vars(3);
    cursor.var64();
    if (!cursor.finished() || id == 0 || id > 100 || type != 0) return {};
    P944InventoryWindow window;
    window.id_ = id;
    return window;
  }

  [[nodiscard]] std::uint8_t id() const noexcept { return id_; }
  [[nodiscard]] bool isStorage() const noexcept { return id_ != 0 && !mount_.id(); }
  [[nodiscard]] bool matchesMount(std::uint8_t id, std::uint32_t slot) const noexcept {
    return mount_.matches(id, slot);
  }

  // ContainerOpen alone does not distinguish storage layouts. Only a full
  // LevelEntity snapshot with no dynamic ID and no backing item identifies
  // the slots of a single or double chest.
  void observeContents(std::uint32_t id, std::uint32_t count, const P2225FullContainerNameView& container,
                       const P2225ItemInstanceNewView& storage) {
    if (!isStorage() || id_ != id) return;
    capacity_ = (count == 27 || count == 54) && container.name == 7 && !container.dynamic_id &&
                detail::IsP944EmptyItem(storage) ? count : 0;
  }

  [[nodiscard]] bool hasChest(std::uint8_t id) const noexcept { return id == id_ && capacity_ != 0; }
  [[nodiscard]] bool matchesChest(std::uint8_t id, std::uint32_t slot) const noexcept {
    return hasChest(id) && slot < capacity_;
  }

 private:
  P944MountWindow mount_;
  std::uint8_t id_ = 0;
  std::uint32_t capacity_ = 0;
};

} // namespace magicstar::packet_adapters
