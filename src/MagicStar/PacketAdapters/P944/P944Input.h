#pragma once

#include "MagicStar/PacketAdapters/P121/P121Protocol.h"
#include "MagicStar/PacketAdapters/P944/P944ChunkDelivery.h"
#include "MagicStar/PacketAdapters/P944/P944Registry.h"
#include "MagicStar/PacketAdapters/P975/P975PlayerAuthInput.h"

namespace magicstar::packet_adapters {
namespace detail {
template <Legacy924Or944 Target>
inline constexpr auto kP944StrictBlockProjection =
    Target == Legacy924Or944::P924 ? ProjectP2225BlockToP924 : ProjectP2225BlockToP944;

template <LegacyItemUseLayout Layout, typename TerrainProjector = P944BlockProjector>
inline P975InventoryStatus ConvertP944Transaction(
    std::string_view bytes, std::size_t& consumed, std::string& output,
    const P975TransactionResolvers& resolve, std::optional<std::uint32_t> implicitVariant,
    P944BlockProjector project, TerrainProjector terrain = Layout == LegacyItemUseLayout::WithCooldown
        ? ProjectP2225TerrainToP944 : ProjectP2225TerrainToP924) {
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
  status = ReadP975TransactionActions(cursor, writer, resolve, project);
  if (status != Status::Converted) return status;
  if (variant >= 2) {
    P1001ActorInteraction actor;
    const auto projectWorld = [project, terrain](std::uint32_t loaded) {
      if (auto exact = project(loaded)) return exact;
      // A display-only air substitution has no clickable surface.
      const auto displayed = terrain(loaded);
      return displayed == 0xdbf44120U ? std::nullopt : displayed;
    };
    status = ReadP975Use<Layout>(cursor, writer, resolve, variant, actor, project, projectWorld);
    if (status != Status::Converted) return status;
  }
  if (!cursor.valid() || (!implicitVariant && !cursor.finished())) return Status::Malformed;
  status = writer.finish(output);
  if (status == Status::Converted) consumed = cursor.offset();
  return status;
}

template <Legacy924Or944 Target>
inline constexpr auto kP944UseLayout = Target == Legacy924Or944::P924
    ? LegacyItemUseLayout::P924 : LegacyItemUseLayout::WithCooldown;

inline P975InventoryStatus ConvertP121Transaction(
    int protocol, std::string_view bytes, std::size_t& consumed, std::string& output,
    const P975TransactionResolvers& resolve, std::optional<std::uint32_t> implicitVariant,
    P944BlockProjector project) {
    const auto terrain = LegacyTerrainProjector(protocol);
    if (protocol <= 686) {
        return ConvertP944Transaction<LegacyItemUseLayout::BeforePrediction>(
            bytes, consumed, output, resolve, implicitVariant, project, terrain);
    }
    return ConvertP944Transaction<LegacyItemUseLayout::P924>(
        bytes, consumed, output, resolve, implicitVariant, project, terrain);
}

[[nodiscard]] constexpr LegacyStackRequestLayout P121StackRequestLayout(int protocol) {
    if (protocol <= 686) return LegacyStackRequestLayout::P685;
    if (protocol == 712) return LegacyStackRequestLayout::P712;
    if (protocol == 729) return LegacyStackRequestLayout::P729;
    if (protocol == 748) return LegacyStackRequestLayout::P748;
    return LegacyStackRequestLayout::Modern;
}
} // namespace detail

template <Legacy924Or944 Target = Legacy924Or944::P944>
[[nodiscard]] inline P975InventoryStatus ConvertP944TransactionBodyToP2225(
    std::string_view body, std::string& output, const P975TransactionResolvers& resolve,
    P944BlockProjector project = detail::kP944StrictBlockProjection<Target>) {
    std::size_t consumed = 0;
    return detail::ConvertP944Transaction<detail::kP944UseLayout<Target>>(
        body, consumed, output, resolve, std::nullopt, project);
}

[[nodiscard]] inline P975InventoryStatus ConvertP121TransactionBodyToP2225(
    int protocol, std::string_view body, std::string& output, const P975TransactionResolvers& resolve,
    P944BlockProjector project) {
    if (P121ReadinessBit(protocol) == 0) return P975InventoryStatus::Unsupported;
    std::size_t consumed = 0;
    return detail::ConvertP121Transaction(protocol, body, consumed, output, resolve, std::nullopt, project);
}

[[nodiscard]] inline ItemStackRequestConversionStatus ConvertP121ItemStackRequestBodyToP2225(
    int protocol, std::string_view body, std::string& output, const P975StackRequestItemResolver& resolve,
    P944BlockProjector project) {
    if (P121ReadinessBit(protocol) == 0) return ItemStackRequestConversionStatus::Unsupported;
    return convertP1001ItemStackRequestBodyToP2225(
        body, output, nullptr, resolve, project, protocol <= 686 ? 62 : 63, detail::P121StackRequestLayout(protocol));
}

template <Legacy924Or944 Target = Legacy924Or944::P944>
[[nodiscard]] inline PlayerAuthInputConversionStatus ConvertP944PlayerAuthInputFrameToP2225(
    std::string_view frame, std::string& output, const P975PlayerAuthInputResolvers& resolve,
    P944BlockProjector project = detail::kP944StrictBlockProjection<Target>) {
    return convertLegacyPlayerAuthInputToP2225(frame, output,
        [&](std::string_view bytes, std::size_t& consumed, std::string& nested) {
            return detail::ConvertP944Transaction<detail::kP944UseLayout<Target>>(
                bytes, consumed, nested, resolve.transaction, 2, project);
        },
        [&](std::string_view bytes, std::size_t& consumed, std::string& nested) {
            return convertP1001SingleItemStackRequestPrefixToP2225(
                bytes, consumed, nested, resolve.stack_request, project,
                Target == Legacy924Or944::P924 ? 63 : 66);
        });
}

[[nodiscard]] inline PlayerAuthInputConversionStatus ConvertP121PlayerAuthInputFrameToP2225(
    int protocol, std::string_view frame, std::string& output, const P975PlayerAuthInputResolvers& resolve,
    P944BlockProjector project) {
    if (P121ReadinessBit(protocol) == 0) return PlayerAuthInputConversionStatus::Unsupported;
    auto convert = [&]<LegacyPlayerAuthInputLayout Layout> {
        return convertLegacyPlayerAuthInputToP2225<Layout>(frame, output,
            [&](std::string_view bytes, std::size_t& consumed, std::string& nested) {
                return detail::ConvertP121Transaction(protocol, bytes, consumed, nested, resolve.transaction, 2, project);
            },
            [&](std::string_view bytes, std::size_t& consumed, std::string& nested) {
                return convertP1001SingleItemStackRequestPrefixToP2225(
                    bytes, consumed, nested, resolve.stack_request, project, protocol <= 686 ? 62 : 63,
                    detail::P121StackRequestLayout(protocol));
            });
    };
    if (protocol <= 686) return convert.template operator()<LegacyPlayerAuthInputLayout::P685>();
    if (protocol == 712) return convert.template operator()<LegacyPlayerAuthInputLayout::P712>();
    if (protocol == 729) return convert.template operator()<LegacyPlayerAuthInputLayout::P729>();
    if (protocol == 748) return convert.template operator()<LegacyPlayerAuthInputLayout::P748>();
    return convert.template operator()<LegacyPlayerAuthInputLayout::Modern>();
}

[[nodiscard]] inline P975InventoryStatus ConvertP944EquipmentBodyToP2225(
    std::string_view body, std::string& output, const P975ItemResolvers& resolve,
    P944BlockProjector project = ProjectP2225BlockToP944) {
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
    detail::WriteP2225ItemFromP975(view, writer, resolve, project);
    writer.append(cursor.take(3));
    return writer.finish(cursor, false, output);
}
} // namespace magicstar::packet_adapters
