#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P2168/Data/P2168ItemRegistryData.h"

namespace magicstar::packet_adapters {

using P671InventorySha256 = std::optional<std::string> (*)(std::string_view);

enum class P671NativeRegistryOrderPolicy : std::uint8_t {
    ExactWindowsOnly, PermitReviewedHelixOrder,
};

enum class P671NativeRegistryOrder : std::uint8_t {
    WindowsCapture, ReviewedHelix2660,
};

namespace detail {

// Both whole native 26.60.6 #162 captures have 2,080 entries and identical
// complete raw records keyed by explicit signed item ID (including the
// entire opaque NBT). Only this separately pinned row order is admitted
// by the optional 671 lab policy, not arbitrary canonicalization.
inline constexpr std::size_t kP671ReviewedNativeRegistrySize = 113566;
inline constexpr std::string_view kP671ReviewedHelixNativeRegistrySha256 =
    "43a9ef888f7d13911c9203daf5a533000cdb62602a2886d54ffc2e4bea70e71b";

} // namespace detail

[[nodiscard]] inline std::optional<P671NativeRegistryOrder> VerifyP671NativeRegistryOrder(
    std::string_view body, P671InventorySha256 sha256,
    P671NativeRegistryOrderPolicy policy = P671NativeRegistryOrderPolicy::ExactWindowsOnly) {
    if (body.size() != detail::kP671ReviewedNativeRegistrySize || !sha256) return std::nullopt;
    const auto digest = sha256(body);
    if (!digest) return std::nullopt;
    if (*digest == detail::kP2168ItemRegistrySourceSha256)
        return P671NativeRegistryOrder::WindowsCapture;
    if (policy == P671NativeRegistryOrderPolicy::PermitReviewedHelixOrder &&
        *digest == detail::kP671ReviewedHelixNativeRegistrySha256)
        return P671NativeRegistryOrder::ReviewedHelix2660;
    return std::nullopt;
}

} // namespace magicstar::packet_adapters
