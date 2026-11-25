#include "MagicStar/PacketAdapters/InventoryFeedbackObservation.h"
#include "MagicStar/PacketAdapters/p2193_gameplay.h"
#include "MagicStar/PacketAdapters/p2193_inventory_feedback.h"
#include "MagicStar/Runtime/P2193WorldPublication.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace magicstar::tests {
namespace {

using namespace packet_adapters;
using Status = P2193InventoryStatus;
using namespace std::string_view_literals;

void require(bool condition, const char* message) {
  if (!condition) throw std::runtime_error(message);
}

std::optional<std::string> fixtureDigest(std::string_view body) {
  std::size_t offset = 0;
  const auto count = wire::readVarUInt<std::uint32_t>(body, offset);
  if (count == detail::kP2193SourceItemCount)
    return std::string(detail::kP2193CanonicalSourceItemsSha256);
  if (count == detail::kP2193ItemOrder.size())
    return std::string(detail::kP2193TargetItemsSha256);
  return std::nullopt;
}

P2193PreparedItemRegistry makeFixtureRegistry() {
  std::string source;
  wire::appendVarUInt32(source, detail::kP2193SourceItemCount);
  const auto appendEntry = [&](std::int16_t id) {
    const auto name = "minecraft:fixture_" + std::to_string(id);
    wire::appendVarUInt32(source, static_cast<std::uint32_t>(name.size()));
    source.append(name);
    const auto bits = static_cast<std::uint16_t>(id);
    source.push_back(static_cast<char>(bits & 0xffU));
    source.push_back(static_cast<char>(bits >> 8));
    source.append("\0\0\x0a\0\0"sv);
  };
  for (const auto id : detail::kP2193ItemOrder) appendEntry(id);
  for (const auto id : std::array<std::int16_t, 4>{791, -1248, -1251, -1247}) appendEntry(id);
  P2193PreparedItemRegistry registry;
  require(PrepareP2193ItemRegistry(source, fixtureDigest, registry) == ItemRegistryStatus::Converted &&
              registry.binding && registry.binding->ToTargetItemId(883) == 882,
          "prepare a binding with the 2193 item map");
  return registry;
}

void checkInventoryDecisionProjection(const P2193PreparedItemRegistry& registry) {
  using Disposition = P2193WorldSendDisposition;
  constexpr P2193WorldPrerequisites enteringWorld{true, false};
  constexpr P2193WorldPrerequisites started{true, true};
  constexpr auto response = DescribeP2193WorldPacket(148);
  constexpr auto items = DescribeP2193WorldPacket(162);

  // A rejected request -7 followed by successful request -8 with no slot changes.
  constexpr auto decisions = "\2\1\15\0\0\17\1\0"sv;
  const auto observation = ReadInventoryResponseObservation(decisions);
  require(observation && observation->total == 2 && observation->captured == 2 &&
              observation->entries[0].request_id == -7 && observation->entries[0].status == 1 &&
              observation->entries[1].request_id == -8 && observation->entries[1].status == 0,
          "observe the signed BDS request IDs and exact statuses");
  require(!ReadInventoryResponseObservation(decisions.substr(0, decisions.size() - 1)),
          "an incomplete native batch cannot produce a partial observation");
  std::string largeBatch(1, '\21');
  for (unsigned index = 0; index < 17; ++index) largeBatch.append("\1\15\0"sv);
  const auto limited = ReadInventoryResponseObservation(largeBatch);
  require(limited && limited->total == 17 && limited->captured == 16,
          "retain the full batch count while bounding the observed entries");

  P2193WorldPublication world;
  const auto responseSend = world.select(response, started);
  const auto decision = PrepareP2193WorldPayload(response, std::string(decisions), {});
  require(world.select(response, enteringWorld).disposition == Disposition::Skip &&
              responseSend.disposition == Disposition::Forward && !responseSend.itemBinding &&
              decision.disposition == Disposition::Forward && decision.bytes == decisions,
          "after StartGame the native stack decisions reach 2193 before any item registry");
  require(PrepareP2193WorldPayload(response, std::string(decisions.substr(0, 7)), {}).disposition ==
              Disposition::Reject &&
              PrepareP2193WorldPayload(response, std::string("\1\104\15\0", 4), {}).disposition ==
              Disposition::Skip,
          "truncated and unsupported stack decisions cannot become a client update");

  constexpr auto content = DescribeP2193WorldPacket(49);
  constexpr auto slot = DescribeP2193WorldPacket(50);
  require(world.select(content, started).disposition == Disposition::Skip &&
              world.select(slot, started).disposition == Disposition::Skip &&
              world.commit(items, started, world.select(items, started), registry.binding) ==
                  Disposition::Forward,
          "server inventory snapshots require the current published item registry");
  const auto emptyContent = std::string("\7\1", 2) + std::string(18, '\0');
  const auto clearedSlot = std::string("\7\4", 2) + std::string(10, '\0');
  const auto contentFields = ReadSentInventoryUpdateObservation(content.wireId, emptyContent);
  const auto slotFields = ReadSentInventoryUpdateObservation(slot.wireId, clearedSlot);
  require(contentFields && contentFields->window == 7 && contentFields->slot_or_count == 1 &&
              slotFields && slotFields->window == 7 && slotFields->slot_or_count == 4,
          "observe windows and slot indices without retaining item contents");
  for (const auto& [route, body] : {std::pair{content, emptyContent}, std::pair{slot, clearedSlot}}) {
    const auto selected = world.select(route, started);
    const auto projected = PrepareP2193WorldPayload(route, body, {.itemBinding = selected.itemBinding.get()});
    require(selected.disposition == Disposition::Forward && selected.itemBinding == registry.binding &&
                projected.disposition == Disposition::Forward && projected.bytes == body,
            "project an authoritative empty inventory item through the current binding");
  }
}

void checkRequestObservation(const P2193ItemBinding& binding) {
  constexpr auto request = "\x21\0\0\0\0\0\0"sv;
  const auto decisions = std::string(1, '\1') + std::string(request);
  InventoryRequestObservation standalone;
  std::string output;
  require(ConvertP2193StackRequestToP2225(decisions, output, binding, nullptr, &standalone) == Status::Converted &&
              output == decisions && standalone.total == 1 && standalone.captured().front() == -17,
          "preserve 2193 standalone request bytes and observe the signed ID");

  const auto prefix = std::string(8 * 4, '\0') + std::string("\1\x48", 2) + std::string(24, '\0');
  const auto input = prefix + std::string("\0\1", 2) + std::string(request) + std::string(31, '\0');
  const P2193InteractionAccess access{binding, {}, {}};
  InventoryRequestObservation embedded;
  require(ConvertP2193GameplayInputToP2225(input, output, access, &embedded) == Status::Converted &&
              output == input && embedded.total == 1 && embedded.captured().front() == -17,
          "observe an embedded request without changing the 2193 movement frame");

  std::string larger(1, '\21');
  for (unsigned index = 0; index < 16; ++index) larger.append(request);
  larger.append("\4\0\0\0\0\0\0"sv);
  InventoryRequestObservation bounded;
  require(ConvertP2193StackRequestToP2225(larger, output, binding, nullptr, &bounded) == Status::Converted &&
              output == larger && bounded.total == 17 && bounded.captured().size() == 16 &&
              bounded.captured().back() == -17,
          "observe repeated IDs in order, preserving bytes and continuing after the diagnostic cap");
  InventoryRequestObservation incomplete;
  require(ConvertP2193StackRequestToP2225(std::string_view(larger).substr(0, larger.size() - 1), output,
                                        binding, nullptr, &incomplete) == Status::Malformed &&
              output == larger,
          "the observation must preserve failure and output atomicity");
}

void checkWorldPublication(const P2193PreparedItemRegistry& registry) {
  using Disposition = P2193WorldSendDisposition;
  constexpr P2193WorldPrerequisites packsPending{false, false};
  constexpr P2193WorldPrerequisites enteringWorld{true, false};
  constexpr P2193WorldPrerequisites started{true, true};
  constexpr auto start = DescribeP2193WorldPacket(11);
  constexpr auto items = DescribeP2193WorldPacket(162);
  constexpr auto biomes = DescribeP2193WorldPacket(122);
  constexpr auto spawn = DescribeP2193WorldPacket(2);
  constexpr auto transaction = DescribeP2193WorldPacket(30);
  constexpr auto recipes = DescribeP2193WorldPacket(52);
  constexpr auto unlocks = DescribeP2193WorldPacket(199);

  P2193WorldPublication world;
  require(world.select(start, packsPending).disposition == Disposition::Reject &&
              world.select(start, enteringWorld).disposition == Disposition::Forward &&
              world.select(items, enteringWorld).disposition == Disposition::Reject,
          "pack stack confirmation gates StartGame and the registry follows it");
  const auto early = world.select(transaction, started);
  require(early.disposition == Disposition::Forward && !early.itemBinding &&
              world.select(transaction, enteringWorld).disposition == Disposition::Skip,
          "valid empty transactions may precede the published item registry");
  require(world.select(recipes, started).disposition == Disposition::Skip &&
              world.select(unlocks, started).disposition == Disposition::Skip &&
              world.select(biomes, started).disposition == Disposition::Reject,
          "bind-dependent packets and biomes require the item registry");
  const auto registrySend = world.select(items, started);
  require(world.commit(items, started, registrySend, {}) == Disposition::Reject &&
              world.commit(items, started, registrySend, registry.binding) == Disposition::Forward &&
              world.itemBinding() == registry.binding,
          "pre-send registry publication requires a prepared binding");
  require(world.select(items, started).disposition == Disposition::Reject &&
              world.select(start, started).disposition == Disposition::Reject &&
              world.commit(transaction, started, early, {}) == Disposition::Skip,
          "duplicates and the unbound in-flight transaction cannot replace current state");
  require(world.select(recipes, enteringWorld).disposition == Disposition::Skip &&
              world.select(unlocks, packsPending).disposition == Disposition::Skip &&
              world.select(recipes, started).itemBinding == registry.binding &&
              world.select(unlocks, started).itemBinding == registry.binding,
          "recipe traffic needs pack, StartGame and item binding state before either biome or spawn");
  require(world.select(spawn, started).disposition == Disposition::Reject &&
              world.commit(biomes, started, world.select(biomes, started), {}) == Disposition::Forward &&
              world.biomesForwarded() &&
              world.select(spawn, started).disposition == Disposition::Forward,
          "spawn is available once the biome catalogue is published");
  require(PrepareP2193WorldPayload(spawn, std::string("\0\0\0\x03", 4), {}).disposition ==
              Disposition::Forward &&
              PrepareP2193WorldPayload(spawn, "wrong body", {}).disposition == Disposition::Reject,
          "the world spawn lane only accepts the spawn status");

  const P2193WorldPublication replacement;
  require(!replacement.itemBinding() && !replacement.biomesForwarded() &&
              replacement.select(recipes, started).disposition == Disposition::Skip,
          "a replacement connection starts with its own world publication");
}

}  // namespace

void runP2193InventoryFeedbackTests() {
  constexpr auto normal = "\0\0\0\0"sv;
  constexpr auto mismatch = "\0\0\1\0"sv;
  // Container 0, hotbar slot 8, one apple with stack network ID -3, then air.
  constexpr auto apple_source = "\0\0\0\1\0\1\0\0\10\x73\3\1\0\0\1\5\0\12"
                                "\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0"sv;
  constexpr auto apple_target = "\0\0\0\1\0\1\0\0\10\x72\3\1\0\0\1\5\0\12"
                                "\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0"sv;
  const auto registry = makeFixtureRegistry();
  checkWorldPublication(registry);
  checkInventoryDecisionProjection(registry);
  const auto& binding = *registry.binding;
  checkRequestObservation(binding);
  const auto convert = [&](std::string_view body, std::string& output) {
    return ConvertP2225InventoryTransactionToP2193(body, output, binding);
  };

  std::string output = "sentinel";
  for (const auto body : {normal, mismatch}) {
    require(ConvertP2225BootstrapInventoryTransactionToP2193(body, output) == Status::Converted &&
                output == body && convert(body, output) == Status::Converted && output == body,
            "empty Normal and Mismatch should be unchanged with or without a binding");
  }
  require(ConvertP2225BootstrapInventoryTransactionToP2193(apple_source, output) == Status::Unsupported &&
              output == mismatch,
          "a populated reply needs the current item binding");
  require(convert(apple_source, output) == Status::Converted && output == apple_target,
          "change only the apple registry ID and preserve the real slot and stack network ID");
  auto aliased = std::string(apple_source);
  require(convert(aliased, aliased) == Status::Converted && aliased == apple_target,
          "transaction input may be the output buffer");

  for (std::size_t size = 0; size < apple_source.size(); ++size) {
    require(convert(apple_source.substr(0, size), output) == Status::Malformed && output == apple_target,
            "reject each truncated transaction without committing partial items");
  }
  auto unsupported = std::string(apple_source);
  unsupported.replace(9, 2, "\x17\x03"sv);  // 2225 frostbite spawn egg.
  require(convert(unsupported, output) == Status::Unsupported && output == apple_target,
          "a source-only item must never escape with an unrelated numeric identity");
  unsupported.assign(apple_source);
  unsupported[2] = '\1';
  require(convert(unsupported, output) == Status::Unsupported && output == apple_target,
          "decline a Mismatch that carries actions");
  unsupported.assign(apple_source);
  unsupported[0] = '\2';
  require(convert(unsupported, output) == Status::Unsupported && output == apple_target,
          "decline an outbound transaction with a client request ID");
  unsupported.assign(apple_source);
  unsupported[4] = '\1';
  require(convert(unsupported, output) == Status::Unsupported && output == apple_target,
          "decline an unknown inventory action source");
  require(convert("\0\0\5\0"sv, output) == Status::Malformed && output == apple_target,
          "decline an unknown transaction discriminator");
  require(convert("\0\0\0\x81\4"sv, output) == Status::TooLarge && output == apple_target,
          "bound the transaction action count");

  // Vanilla 2193 S2C frame #387 without the frame header. The oak log and
  // its block state have the same identities in the two advertised registries.
  constexpr auto oak_log = "\x00\x00\x00\x02\x00\x01\x00\x00\x01\x00\x00\x00\x00"
                           "\x00\x00\x00\x00\x11\x00\x10\x00\x00\x01\x22\xa3\xfc\xe9"
                           "\x89\x03\x0a\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x03"
                           "\x00\x00\x01\x11\x00\x10\x00\x00\x00\xa3\xfc\xe9\x89\x03"
                           "\x0a\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"
                           "\x00\x00\x00\x00\x00"sv;
  require(convert(oak_log, output) == Status::Converted && output == oak_log,
          "native normal reply must retain both actions, stack network ID and exact block state");

  auto changed_block = std::string(apple_source);
  changed_block.replace(9, 2, "\x37\0"sv);  // minecraft:redstone_wire.
  changed_block.replace(16, 1, "\xfb\xd0\x48"sv);
  auto expected_block = changed_block;
  expected_block.replace(16, 3, "\xdc\xdc\xec\x98\x0e"sv);
  require(convert(changed_block, output) == Status::Converted && output == expected_block,
          "project the exact same redstone-wire state to its 2193 block ID");
  changed_block.replace(16, 3, "\x94\x89\xeb\x42"sv);  // 2225 icicle.
  require(convert(changed_block, output) == Status::Unsupported && output == expected_block,
          "a source-only terrain alias cannot change an inventory item's identity");

  struct FeedbackBody {
    std::uint32_t id;
    std::string_view bytes;
  };
  for (const auto& [id, body] : std::array{
           FeedbackBody{146, "\0"sv},
           // Native enchant-1-4294967295 from content-native-20261120.
           FeedbackBody{146, "\1\36\0\0\0\0\2\0\1\x29\5\2\11\2\x29\5\2\22\3\x29\5"
                             "\23native probe option\xff\xff\xff\xff\x0f"sv},
           FeedbackBody{149, "\5\0\0\x80\2\0\x80\4\0\x80\6\0\x80\10\0\x80"sv},
           FeedbackBody{317, "\3\x1d\0\x3f\1\0\0\0\0\x42\1\x78\x56\x34\x12"sv},
       }) {
    require(IsP2193InventoryFeedbackPacket(id) &&
                ConvertP2225InventoryFeedbackToP2193(id, body, output) == Status::Converted &&
                output == body,
            "preserve feedback fields including recipe IDs, signed damage and dynamic container IDs");
    for (std::size_t size = 0; size < body.size(); ++size) {
      require(ConvertP2225InventoryFeedbackToP2193(id, body.substr(0, size), output) == Status::Malformed &&
                  output == body,
              "decline each truncated feedback body atomically");
    }
    const auto trailing = std::string(body) + '\0';
    require(ConvertP2225InventoryFeedbackToP2193(id, trailing, output) == Status::Malformed && output == body,
            "require full feedback body consumption");
  }
  const auto previous = output;
  require(ConvertP2225InventoryFeedbackToP2193(149, "\1\12\1\0"sv, output) == Status::Unsupported &&
              ConvertP2225InventoryFeedbackToP2193(317, "\1\x43\0"sv, output) == Status::Unsupported &&
              ConvertP2225InventoryFeedbackToP2193(317, "\1\x42\2"sv, output) == Status::Malformed &&
              output == previous,
          "unknown armour slots, newer container names and invalid option markers must be atomic");
  require(!IsP2193InventoryFeedbackPacket(30) && !IsP2193InventoryFeedbackPacket(148) &&
              ConvertP2225InventoryFeedbackToP2193(148, "\0"sv, output) == Status::Unsupported &&
              output == previous,
          "transaction and stack responses must use their own admission and conversion routes");
}

}  // namespace magicstar::tests
