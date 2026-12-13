#pragma once

#include <bit>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

#include "MagicStar/PacketAdapters/P1001CreativeTake.h"
#include "MagicStar/PacketAdapters/P1001WorkbenchCatalog.h"

namespace magicstar::packet_adapters {
namespace detail {

inline constexpr std::uint8_t kP2225WorkbenchAutoCraftVariant = 11;

[[nodiscard]] inline bool StartsWithP2225WorkbenchAutoCraft(std::string_view body) {
  P2225InventoryCursor cursor(body);
  const auto requests = cursor.var32();
  cursor.signed32();
  const auto actions = cursor.var32();
  const auto variant = cursor.var32();
  return cursor.valid() && requests != 0 && actions != 0 && variant == kP2225WorkbenchAutoCraftVariant;
}

[[nodiscard]] inline P2225InventoryConversionStatus ReadP2225WorkbenchVariant(
    P2225InventoryCursor& cursor, std::uint8_t expected_variant, std::uint8_t expected_selector) {
  using Status = P2225InventoryConversionStatus;
  const auto variant = cursor.var32();
  const auto selector = cursor.byte();
  if (!cursor.valid()) return Status::Malformed;
  if (variant != expected_variant) return Status::Unsupported;
  if (selector != expected_selector) return Status::Malformed;
  return Status::Converted;
}

inline void AppendP1001WorkbenchIngredientInt16(std::string& converted, std::int16_t value) {
  const auto bits = static_cast<std::uint16_t>(value);
  converted.push_back(static_cast<char>(bits & 0xffU));
  converted.push_back(static_cast<char>(bits >> 8));
}

}  // namespace detail

// The caller supplies the confirmed workbench and delivered recipe catalog.
// BDS still validates live ingredient stacks and determines craft feedback.
[[nodiscard]] inline P2225InventoryConversionStatus ConvertP2225WorkbenchCraftToP1001(
    std::string_view body, std::string& output, const P1001WorkbenchCatalog& catalog,
    const P1001MainHandItemAccess& item_access) {
  using Status = P2225InventoryConversionStatus;
  constexpr std::uint8_t kAutoCraft = 13;
  constexpr std::uint8_t kConsume = 5;
  constexpr std::uint8_t kP2225ResultsVariant = 18;
  constexpr std::uint8_t kP2225ResultsSelector = 20;
  constexpr std::uint8_t kPlace = static_cast<std::uint8_t>(detail::P1001StackTransferAction::Place);
  constexpr std::uint8_t kCreatedOutputSlot = 50;
  constexpr std::uint8_t kDefaultDescriptor = 1;
  constexpr std::int32_t kWildcardAux = 32767;

  if (body.size() > kP1001PersonalStackRequestBodyBudget) return Status::TooLarge;
  detail::P2225InventoryCursor cursor(body);
  const auto requests = cursor.var32();
  const auto request_id = cursor.signed32();
  const auto actions = cursor.var32();
  const auto request_prefix = cursor.since(0);
  if (!cursor.valid() || request_id >= 0 || request_id % 2 == 0) return Status::Malformed;
  if (requests != 1 || actions != 4) return Status::Unsupported;

  auto status = detail::ReadP2225WorkbenchVariant(cursor, detail::kP2225WorkbenchAutoCraftVariant, kAutoCraft);
  if (status != Status::Converted) return status;
  const auto recipe_id = cursor.var32();
  const auto craft_count = cursor.byte();
  const auto ingredients = cursor.var32();
  if (!cursor.valid()) return Status::Malformed;
  if (craft_count != 1 || ingredients != 1) return Status::Unsupported;

  status = detail::ReadP2225WorkbenchVariant(cursor, kDefaultDescriptor, kDefaultDescriptor);
  if (status != Status::Converted) return status;
  const auto ingredient_name = cursor.slice();
  const auto ingredient_aux = cursor.signed32();
  const auto ingredient_count = detail::ReadP2225ItemFixed16(cursor);

  status = detail::ReadP2225WorkbenchVariant(cursor, kConsume, kConsume);
  if (status != Status::Converted) return status;
  const auto consume_count = cursor.byte();
  const auto ingredient_slot = detail::ReadP2225StackTransferSlot(cursor);
  if (!ingredient_slot) return Status::Malformed;

  status = detail::ReadP2225WorkbenchVariant(cursor, kP2225ResultsVariant, kP2225ResultsSelector);
  if (status != Status::Converted) return status;
  const auto results = cursor.var32();
  if (!cursor.valid()) return Status::Malformed;
  if (results != 1) return Status::Unsupported;
  P2225StackRequestItemView result;
  if (!ReadP2225StackRequestItem(cursor, result)) return Status::Malformed;
  const auto result_crafts = cursor.byte();

  status = detail::ReadP2225WorkbenchVariant(cursor, kPlace, kPlace);
  if (status != Status::Converted) return status;
  const auto place_count = cursor.byte();
  const auto result_slot = detail::ReadP2225StackTransferSlot(cursor);
  const auto destination_slot = detail::ReadP2225StackTransferSlot(cursor);
  if (!result_slot || !destination_slot) return Status::Malformed;
  const auto filter_start = cursor.offset();
  const auto filters = cursor.var32();
  if (!cursor.valid()) return Status::Malformed;
  if (filters != 0) return Status::Unsupported;
  const auto origin = cursor.take(4);
  if (!cursor.finished()) return Status::Malformed;

  if (ingredient_slot->container.dynamic_id ||
      ingredient_slot->container.name != detail::kP1001WorkbenchGridContainer ||
      ingredient_slot->slot != detail::kP1001WorkbenchInputSlot || ingredient_slot->handle <= 0 ||
      result_slot->container.dynamic_id || result_slot->container.name != kP1001CreatedOutputContainer ||
      result_slot->slot != kCreatedOutputSlot || result_slot->handle != request_id ||
      destination_slot->container.dynamic_id ||
      !detail::IsP1001StackSlotAllowed(destination_slot->container.name, destination_slot->slot,
                                      P1001StackSlotScope::PlayerInventory) ||
      std::bit_cast<std::int32_t>(wire::little32(origin)) != -1) {
    return Status::Unsupported;
  }

  const auto* recipe = catalog.Find(recipe_id);
  if (recipe_id == 0 || !recipe || !item_access.binding || !item_access.resolve ||
      ingredient_count < 1 || ingredient_count > 64 || ingredient_count != recipe->ingredient_count ||
      ingredient_count != consume_count || ingredient_aux < 0 || ingredient_aux >= kWildcardAux ||
      (recipe->ingredient_aux != kWildcardAux && ingredient_aux != recipe->ingredient_aux) ||
      ingredient_name == "minecraft:air" ||
      !item_access.binding->MatchesBackendItemName(recipe->ingredient_id, ingredient_name)) {
    return Status::Unsupported;
  }
  const auto ingredient_identity = item_access.resolve(
      recipe->ingredient_id, static_cast<std::uint32_t>(ingredient_aux));
  if (!ingredient_identity || ingredient_identity->identifier != ingredient_name) return Status::Unsupported;

  if (result_crafts != 1 || result.descriptor_variant != 1 || result.count < 1 || result.count > 64 ||
      result.count != recipe->result.count || result.count != place_count ||
      result.metadata < 0 || result.metadata > kWildcardAux ||
      static_cast<std::uint32_t>(result.metadata) != recipe->result.aux ||
      result.identifier == "minecraft:air" || result.user_data != recipe->result_user_data ||
      recipe->result.backend_id == 0 || !std::in_range<std::int16_t>(recipe->result.backend_id)) {
    return Status::Unsupported;
  }
  const auto result_id = static_cast<std::int16_t>(recipe->result.backend_id);
  if (!item_access.binding->MatchesBackendItemName(result_id, result.identifier)) return Status::Unsupported;
  const auto result_identity = item_access.resolve(result_id, recipe->result.aux);
  if (!result_identity || result_identity->identifier != result.identifier ||
      result_identity->blockNetworkId != recipe->result.block_network_id) {
    return Status::Unsupported;
  }
  const auto client_block =
      detail::ProjectP1001ItemBlockForP2225(result_identity->blockNetworkId, item_access.exact_blocks);
  if (!client_block || *client_block != result.block_network_id) return Status::Unsupported;

  std::string converted(request_prefix);
  converted.reserve(body.size());
  converted.push_back(static_cast<char>(kAutoCraft));
  wire::appendVarUInt32(converted, recipe_id);
  // Protocol 1001 keeps both craft-count bytes and a numeric ingredient descriptor.
  converted.push_back(static_cast<char>(craft_count));
  converted.push_back(static_cast<char>(craft_count));
  wire::appendVarUInt32(converted, ingredients);
  converted.push_back(static_cast<char>(kDefaultDescriptor));
  detail::AppendP1001WorkbenchIngredientInt16(converted, recipe->ingredient_id);
  detail::AppendP1001WorkbenchIngredientInt16(converted, static_cast<std::int16_t>(ingredient_aux));
  detail::AppendP1001StackSigned32(converted, ingredient_count);
  converted.push_back(static_cast<char>(kConsume));
  converted.push_back(static_cast<char>(consume_count));
  detail::AppendP1001StackTransferSlot(converted, *ingredient_slot);
  converted.push_back(static_cast<char>(kP1001CraftResultsAction));
  wire::appendVarUInt32(converted, results);
  detail::AppendP1001StackSigned32(converted, result_id);
  converted.append(result.count_bytes);
  wire::appendVarUInt32(converted, recipe->result.aux);
  detail::AppendP1001StackSigned32(converted, std::bit_cast<std::int32_t>(result_identity->blockNetworkId));
  converted.append(result.user_data_bytes);
  converted.push_back(static_cast<char>(result_crafts));
  converted.push_back(static_cast<char>(kPlace));
  converted.push_back(static_cast<char>(place_count));
  detail::AppendP1001StackTransferSlot(converted, *result_slot);
  detail::AppendP1001StackTransferSlot(converted, *destination_slot);
  converted.append(cursor.since(filter_start));
  if (converted.size() > kP1001PersonalStackRequestBodyBudget) return Status::TooLarge;
  output.swap(converted);
  return Status::Converted;
}

}  // namespace magicstar::packet_adapters
