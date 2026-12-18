#pragma once

#include <cstdint>
#include <string_view>

#include "MagicStar/PacketAdapters/P2225/P2225UpdateEquipReader.h"

namespace magicstar::packet_adapters {

class P944MountWindow {
 public:
  P944MountWindow() = default;

  [[nodiscard]] static P944MountWindow Read(std::string_view body) {
    if (body.empty()) return {};
    const auto id = static_cast<std::uint8_t>(body.front());
    if (id == 0 || id > 100) return {};
    const auto layout = detail::ReadP2225MountEquipLayout(body);
    return layout == Layout::Invalid ? P944MountWindow{} : P944MountWindow{id, layout};
  }

  [[nodiscard]] std::uint8_t id() const noexcept { return id_; }
  [[nodiscard]] detail::P2225MountEquipLayout layout() const noexcept { return layout_; }
  [[nodiscard]] bool matches(std::uint8_t window, std::uint32_t slot) const noexcept {
    if (id_ != window) return false;
    switch (layout_) {
      case Layout::Saddle: return slot == 0;
      case Layout::Carpet: return slot == 1;
      case Layout::HorseArmor:
      case Layout::NautilusArmor: return slot < 2;
      case Layout::Invalid: return false;
    }
    return false;
  }

 private:
  using Layout = detail::P2225MountEquipLayout;
  P944MountWindow(std::uint8_t id, Layout layout) : id_(id), layout_(layout) {}
  std::uint8_t id_ = 0;
  Layout layout_ = Layout::Invalid;
};

}  // namespace magicstar::packet_adapters
