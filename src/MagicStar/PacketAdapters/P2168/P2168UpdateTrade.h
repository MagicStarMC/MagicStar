#ifndef MAGICSTAR_PACKET_ADAPTERS_P2168_UPDATE_TRADE_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2168_UPDATE_TRADE_H_

#include <algorithm>
#include <array>
#include <cstddef>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/Common/NetworkNbtReader.h"
#include "MagicStar/PacketAdapters/P2168/P2168CatalogItems.h"
#include "MagicStar/PacketAdapters/P2225/P2225UpdateTradeReader.h"

namespace magicstar::packet_adapters {

enum class P2168UpdateTradeStatus {
  kConverted,
  kInvalidBody,
  kUnknownReference,
  kUnavailableReference,
  kCapacityExceeded,
};

inline constexpr std::size_t kP2168UpdateTradeBudget = detail::kP2225UpdateTradeBudget;

namespace detail {

// These names occur in both registries, but the pinned target's ItemStack
// loader produces an empty stack from their native source tags in the default
// world. Advertising the name alone does not establish usable trade-item
// support.
inline constexpr std::array<std::string_view, 24> kP2168UnavailableTradeItems =
    {"minecraft:black_cushion",       "minecraft:blue_cushion",
     "minecraft:brown_cushion",       "minecraft:cyan_cushion",
     "minecraft:gray_cushion",        "minecraft:green_cushion",
     "minecraft:item.straw_bed",      "minecraft:light_blue_cushion",
     "minecraft:light_gray_cushion",  "minecraft:lime_cushion",
     "minecraft:magenta_cushion",     "minecraft:orange_cushion",
     "minecraft:pink_cushion",        "minecraft:poplar_boat",
     "minecraft:poplar_chest_boat",   "minecraft:poplar_door",
     "minecraft:poplar_hanging_sign", "minecraft:poplar_sign",
     "minecraft:poplar_slab",         "minecraft:purple_cushion",
     "minecraft:red_cushion",         "minecraft:straw_bed",
     "minecraft:white_cushion",       "minecraft:yellow_cushion"};

[[nodiscard]] inline P2168UpdateTradeStatus ValidateP2168TradeBlock(
    NetworkNbtValueView block_field, std::string_view item_name) {
  using Status = P2168UpdateTradeStatus;
  const auto block = ReadP2225TradeBlock(block_field);
  if (!block) return Status::kInvalidBody;
  if (block->version != kP2225TradeBlockVersion) {
    return Status::kUnavailableReference;
  }
  const auto block_name = block->name;
  // Native block-items such as item.bed use the registered item alias while the
  // embedded state remains named minecraft:bed. Other mismatches are unproved.
  if (item_name != block_name &&
      !(item_name.starts_with("minecraft:item.") &&
        block_name.starts_with("minecraft:") &&
        item_name.substr(15) == block_name.substr(10))) {
    return Status::kUnknownReference;
  }
  const auto hashes = HashP2225TradeBlock(*block);
  if (!hashes) return Status::kInvalidBody;
  if (!MatchesP2168BlockProjectionSource(hashes->network_id, hashes->nbt_hash)) {
    return Status::kUnknownReference;
  }
  // Both native loaders agree after source reload normalization. The target
  // discards newly added state properties itself and obtains the strict target
  // state; rewriting Damage would interfere with that native derivation.
  return ProjectP2225BlockNetworkIdToP2168(hashes->network_id)
             ? Status::kConverted
             : Status::kUnavailableReference;
}

[[nodiscard]] inline P2168UpdateTradeStatus ValidateP2168TradeItem(
    NetworkNbtValueView item_field, const P2168ItemBinding& binding) {
  using Status = P2168UpdateTradeStatus;
  const auto item = ReadP2225TradeItem(item_field);
  if (!item) return Status::kInvalidBody;
  const auto item_name = item->name;
  if (!binding.ContainsName(item_name)) {
    const auto* fact = FindP2168CatalogItemFact(item_name);
    return fact && fact->target_id == 0 ? Status::kUnavailableReference
                                        : Status::kUnknownReference;
  }
  if (std::binary_search(kP2168UnavailableTradeItems.begin(),
                         kP2168UnavailableTradeItems.end(), item_name)) {
    return Status::kUnavailableReference;
  }
  return item->block.type == 0 ? Status::kConverted
                               : ValidateP2168TradeBlock(item->block, item_name);
}

[[nodiscard]] inline P2168UpdateTradeStatus ValidateP2168TradeRecipe(
    NetworkNbtValueView recipe, const P2168ItemBinding& binding) {
  using Status = P2168UpdateTradeStatus;
  const auto slots = ReadP2225TradeRecipe(recipe);
  if (!slots) return Status::kInvalidBody;
  for (auto slot : {slots->buy_a, slots->buy_b, slots->sell}) {
    if (slot.type == 0) continue;
    const auto status = ValidateP2168TradeItem(slot, binding);
    if (status != Status::kConverted) return status;
  }
  return Status::kConverted;
}

}  // namespace detail

[[nodiscard]] inline P2168UpdateTradeStatus ConvertP2225UpdateTradeToP2168(
    std::string_view body, const P2168ItemBinding& binding,
    std::string& output) {
  using Status = P2168UpdateTradeStatus;
  if (body.size() > kP2168UpdateTradeBudget) return Status::kCapacityExceeded;
  const auto root = detail::ReadP2225TradeRoot(body);
  if (!root) return Status::kInvalidBody;
  if (body[1] != detail::kP2225TradeWindowType) {
    return Status::kUnavailableReference;
  }
  const auto recipes = detail::ReadP2225TradeRecipes(*root);
  if (!recipes) return Status::kInvalidBody;
  auto status = Status::kConverted;
  if (!detail::VisitNetworkNbtList(*recipes, [&](auto recipe) {
        status = detail::ValidateP2168TradeRecipe(recipe, binding);
        return status == Status::kConverted;
      })) {
    return status == Status::kConverted ? Status::kInvalidBody : status;
  }
  // Keep recipe order, dynamic netId, prices and opaque item data byte-exact.
  // Build before swapping so input may alias the caller's output string.
  std::string converted(body);
  output.swap(converted);
  return Status::kConverted;
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2168_UPDATE_TRADE_H_
