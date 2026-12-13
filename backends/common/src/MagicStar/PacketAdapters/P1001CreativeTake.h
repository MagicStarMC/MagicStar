#pragma once

#include <bit>
#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P1001CreativeContentToP2225.h"
#include "MagicStar/PacketAdapters/P1001MainHandItem.h"
#include "MagicStar/PacketAdapters/P1001PersonalInventoryStack.h"

namespace magicstar::packet_adapters {

inline constexpr std::uint8_t kP1001CraftCreativeAction = 14;
inline constexpr std::uint8_t kP1001CraftResultsAction = 19;
inline constexpr std::uint8_t kP1001CreatedOutputContainer = 60;

namespace detail {
inline constexpr std::uint8_t kP2225CraftCreativeVariant = 12;

[[nodiscard]] inline bool StartsWithP2225CraftCreative(std::string_view body) {
  P2225InventoryCursor cursor(body);
  const auto requests = cursor.var32();
  cursor.signed32();
  const auto actions = cursor.var32();
  const auto variant = cursor.var32();
  return cursor.valid() && requests != 0 && actions != 0 && variant == kP2225CraftCreativeVariant;
}
}  // namespace detail

// The open personal window and delivered catalog belong to the calling session.
[[nodiscard]] inline P2225InventoryConversionStatus ConvertP2225CreativeTakeToP1001(
    std::string_view body, std::string& output, const P1001CreativeCatalog& catalog,
    const P1001MainHandItemAccess& item_access) {
  using Status = P2225InventoryConversionStatus;
  constexpr std::uint8_t kPlace = static_cast<std::uint8_t>(detail::P1001StackTransferAction::Place);
  constexpr std::uint8_t kCreatedOutputSlot = 50;
  constexpr std::uint8_t kP2225CraftResultsVariant = 18;
  constexpr std::uint8_t kP2225CraftResultsSelector = 20;

  if (body.size() > kP1001PersonalStackRequestBodyBudget) return Status::TooLarge;
  detail::P2225InventoryCursor cursor(body);
  const auto requests = cursor.var32();
  const auto request_id = cursor.signed32();
  const auto actions = cursor.var32();
  const auto request_prefix = cursor.since(0);
  if (!cursor.valid() || request_id >= 0 || request_id % 2 == 0) return Status::Malformed;
  if (requests != 1 || actions != 3) return Status::Unsupported;

  const auto creative_variant = cursor.var32();
  const auto creative_selector = cursor.byte();
  if (!cursor.valid()) return Status::Malformed;
  if (creative_variant != detail::kP2225CraftCreativeVariant) return Status::Unsupported;
  if (creative_selector != kP1001CraftCreativeAction) return Status::Malformed;
  const auto creative_start = cursor.offset();
  const auto creative_id = cursor.var32();
  const auto crafts = cursor.byte();
  const auto creative_fields = cursor.since(creative_start);

  const auto results_variant = cursor.var32();
  const auto results_selector = cursor.byte();
  const auto results_start = cursor.offset();
  const auto results = cursor.var32();
  const auto results_count = cursor.since(results_start);
  if (!cursor.valid()) return Status::Malformed;
  if (results_variant != kP2225CraftResultsVariant || results != 1) return Status::Unsupported;
  if (results_selector != kP2225CraftResultsSelector) return Status::Malformed;
  P2225StackRequestItemView result;
  if (!ReadP2225StackRequestItem(cursor, result)) return Status::Malformed;
  const auto result_crafts = cursor.byte();

  const auto transfer_variant = cursor.var32();
  const auto transfer_selector = cursor.byte();
  if (!cursor.valid()) return Status::Malformed;
  if (transfer_variant != kPlace) return Status::Unsupported;
  if (transfer_selector != kPlace) return Status::Malformed;
  const auto count = cursor.byte();
  const auto source = detail::ReadP2225StackTransferSlot(cursor);
  const auto destination = detail::ReadP2225StackTransferSlot(cursor);
  if (!source || !destination) return Status::Malformed;
  const auto filter_start = cursor.offset();
  const auto filters = cursor.var32();
  if (!cursor.valid()) return Status::Malformed;
  if (filters != 0) return Status::Unsupported;
  const auto origin = cursor.take(4);
  if (!cursor.finished()) return Status::Malformed;

  if (crafts != 1 || result_crafts != 1 || result.descriptor_variant != 1 ||
      result.count < 1 || result.count > 64 || count != result.count || result.metadata < 0 ||
      result.metadata > 32767 || std::bit_cast<std::int32_t>(wire::little32(origin)) != -1 ||
      source->container.dynamic_id || source->container.name != kP1001CreatedOutputContainer ||
      source->slot != kCreatedOutputSlot || source->handle != request_id || destination->container.dynamic_id ||
      destination->slot >= detail::P1001PersonalStackSlotCount(
          destination->container.name, P1001StackSlotScope::OpenPersonalInventory)) {
    return Status::Unsupported;
  }

  const auto* item = catalog.Find(creative_id);
  const auto aux = static_cast<std::uint32_t>(result.metadata);
  if (!item || item->backend_id == 0 || item->aux != aux || !item_access.binding || !item_access.resolve)
    return Status::Unsupported;
  const auto backend_name = item_access.binding->FindBackendItemName(item->backend_id);
  if (!backend_name || *backend_name != result.identifier || *backend_name == "minecraft:air")
    return Status::Unsupported;
  const auto identity = item_access.resolve(static_cast<std::int16_t>(item->backend_id), aux);
  if (!identity || identity->identifier != *backend_name || identity->blockNetworkId != item->block_network_id)
    return Status::Unsupported;
  const auto client_block = detail::ProjectP1001ItemBlockForP2225(identity->blockNetworkId, item_access.exact_blocks);
  if (!client_block || *client_block != result.block_network_id) return Status::Unsupported;

  std::string converted(request_prefix);
  converted.reserve(body.size());
  converted.push_back(static_cast<char>(kP1001CraftCreativeAction));
  converted.append(creative_fields);
  converted.push_back(static_cast<char>(kP1001CraftResultsAction));
  converted.append(results_count);
  detail::AppendP1001StackSigned32(converted, item->backend_id);
  converted.append(result.count_bytes);
  wire::appendVarUInt32(converted, aux);
  detail::AppendP1001StackSigned32(converted, std::bit_cast<std::int32_t>(identity->blockNetworkId));
  converted.append(result.user_data_bytes);
  converted.push_back(static_cast<char>(result_crafts));
  converted.push_back(static_cast<char>(kPlace));
  converted.push_back(static_cast<char>(count));
  detail::AppendP1001StackTransferSlot(converted, *source);
  detail::AppendP1001StackTransferSlot(converted, *destination);
  converted.append(cursor.since(filter_start));
  if (converted.size() > kP1001PersonalStackRequestBodyBudget) return Status::TooLarge;
  output.swap(converted);
  return Status::Converted;
}

}  // namespace magicstar::packet_adapters
