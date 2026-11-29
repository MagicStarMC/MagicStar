#pragma once

#include "MagicStar/PacketAdapters/P944/P944Registry.h"
#include "MagicStar/PacketAdapters/P975/P975PlayerAuthInput.h"

namespace magicstar::packet_adapters {
namespace detail {
template <Legacy924Or944 Target>
inline P975InventoryStatus ConvertP944Transaction(
    std::string_view bytes, std::size_t& consumed, std::string& output,
    const P975TransactionResolvers& resolve, std::optional<std::uint32_t> implicitVariant) {
  using Status = P975InventoryStatus;
  if (bytes.size() > kP2225InventoryBodyBudget) return Status::TooLarge;
  P2225InventoryCursor cursor(bytes);
  P2225InventoryWriter writer;
  auto status = ReadP975Request(cursor, writer, implicitVariant ?
      LegacyRequestLayout::Embedded : LegacyRequestLayout::Standalone);
  if (status != Status::Converted) return status;
  const auto variant = implicitVariant ? *implicitVariant : cursor.var32();
  if (!cursor.valid() || variant > 4) return Status::Malformed;
  if (!implicitVariant) writer.var32(variant);
  constexpr auto project = Target == Legacy924Or944::P924 ? ProjectP2225BlockToP924 : ProjectP2225BlockToP944;
  constexpr auto layout = Target == Legacy924Or944::P924 ? LegacyItemUseLayout::P924 : LegacyItemUseLayout::WithCooldown;
  status = ReadP975TransactionActions<project>(cursor, writer, resolve);
  if (status != Status::Converted) return status;
  if (variant >= 2) {
    P1001ActorInteraction actor;
    status = ReadP975Use<project, project, layout>(cursor, writer, resolve, variant, actor);
    if (status != Status::Converted) return status;
  }
  if (!cursor.valid() || (!implicitVariant && !cursor.finished())) return Status::Malformed;
  status = writer.finish(output);
  if (status == Status::Converted) consumed = cursor.offset();
  return status;
}
} // namespace detail

template <Legacy924Or944 Target = Legacy924Or944::P944>
[[nodiscard]] inline P975InventoryStatus ConvertP944TransactionBodyToP2225(
    std::string_view body, std::string& output, const P975TransactionResolvers& resolve) {
    std::size_t consumed = 0;
    return detail::ConvertP944Transaction<Target>(body, consumed, output, resolve, std::nullopt);
}

template <Legacy924Or944 Target = Legacy924Or944::P944>
[[nodiscard]] inline PlayerAuthInputConversionStatus ConvertP944PlayerAuthInputFrameToP2225(
    std::string_view frame, std::string& output, const P975PlayerAuthInputResolvers& resolve) {
    return convertLegacyPlayerAuthInputToP2225(frame, output,
        [&](std::string_view bytes, std::size_t& consumed, std::string& nested) {
            return detail::ConvertP944Transaction<Target>(bytes, consumed, nested, resolve.transaction, 2);
        },
        [&](std::string_view bytes, std::size_t& consumed, std::string& nested) {
            return convertP1001SingleItemStackRequestPrefixToP2225(
                bytes, consumed, nested, resolve.stack_request,
                Target == Legacy924Or944::P924 ? ProjectP2225BlockToP924 : ProjectP2225BlockToP944,
                Target == Legacy924Or944::P924 ? 63 : 66);
        });
}

template <Legacy924Or944 Target = Legacy924Or944::P944>
[[nodiscard]] inline P975InventoryStatus ConvertP944EquipmentBodyToP2225(
    std::string_view body, std::string& output, const P975ItemResolvers& resolve) {
    using Status = P975InventoryStatus;
    if (body.size() > kP2225InventoryBodyBudget) return Status::TooLarge;
    std::size_t runtimeEnd = 0;
    const auto runtime = wire::readVarUInt<std::uint64_t>(body, runtimeEnd);
    if (!runtime || *runtime == 0) return Status::Malformed;
    detail::P2225InventoryCursor cursor(body.substr(runtimeEnd));
    P2225ItemInstanceNewView view;
    if (!detail::ReadP975LegacyItem(cursor, view)) return Status::Malformed;
    detail::P2225InventoryWriter writer;
    writer.append(body.substr(0, runtimeEnd));
    detail::WriteP2225ItemFromP975<Target == Legacy924Or944::P924 ? ProjectP2225BlockToP924 : ProjectP2225BlockToP944>(view, writer, resolve);
    writer.append(cursor.take(3));
    return writer.finish(cursor, false, output);
}
} // namespace magicstar::packet_adapters
