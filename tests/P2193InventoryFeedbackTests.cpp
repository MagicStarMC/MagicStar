#include "MagicStar/PacketAdapters/Common/InventoryFeedbackObservation.h"
#include "MagicStar/PacketAdapters/P2193/P2193Gameplay.h"
#include "MagicStar/PacketAdapters/P2193/P2193InventoryFeedback.h"
#include "MagicStar/PacketAdapters/P2193/P2193WorldContent.h"
#include "MagicStar/Runtime/P2168InventoryBootstrap.h"
#include "MagicStar/Runtime/P2193WorldPublication.h"
#include "fixtures/SeatedPlayer.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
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
  constexpr bool packsConfirmed = true;
  constexpr auto start = DescribeP2193WorldPacket(11);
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

  constexpr auto native_container = "\1\0\15\1\1\106\0\0"sv;
  const auto native_observation = ReadInventoryResponseObservation(native_container);
  require(native_observation && native_observation->captured == 1 &&
              native_observation->entries[0].request_id == -7 && native_observation->entries[0].status == 0 &&
              !ReadInventoryResponseObservation("\1\0\15\1\1\107\0\0"sv) &&
              !ReadInventoryResponseObservation(native_container.substr(0, native_container.size() - 1)),
          "observe native-only containers while rejecting invalid or incomplete fixed responses");
  require(PrepareP2193WorldPayload(response, std::string(native_container), {}).disposition == Disposition::Skip,
          "passive response observation preserves legacy container projection limits");

  P2193WorldPublication world;
  require(world.select(response, packsConfirmed).disposition == Disposition::Skip,
          "omit decisions before StartGame");
  P2193PreparedWorldPayload startGame{.announcedRuntimeId = 42};
  require(world.commit(start, packsConfirmed, world.select(start, packsConfirmed), startGame) ==
              Disposition::Forward,
          "publish StartGame before inventory feedback");
  const auto responseSend = world.select(response, packsConfirmed);
  const auto decision = PrepareP2193WorldPayload(response, std::string(decisions), {});
  require(responseSend.disposition == Disposition::Forward && !responseSend.itemBinding &&
              decision.disposition == Disposition::Forward && decision.bytes == decisions,
          "after StartGame the native stack decisions reach 2193 before any item registry");
  require(PrepareP2193WorldPayload(response, std::string(decisions.substr(0, 7)), {}).disposition ==
              Disposition::Reject &&
              PrepareP2193WorldPayload(response, std::string("\1\104\15\0", 4), {}).disposition ==
              Disposition::Skip,
          "truncated and unsupported stack decisions cannot become a client update");

  constexpr auto content = DescribeP2193WorldPacket(49);
  constexpr auto slot = DescribeP2193WorldPacket(50);
  P2193PreparedWorldPayload itemRegistry{.itemRegistry = registry.binding};
  require(world.select(content, packsConfirmed).disposition == Disposition::Skip &&
              world.select(slot, packsConfirmed).disposition == Disposition::Skip &&
              world.commit(items, packsConfirmed, world.select(items, packsConfirmed), itemRegistry) ==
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
    const auto selected = world.select(route, packsConfirmed);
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

  using Movement = PlayerMovementInputStatus;
  // The ordinary packet has an empty flag list. The request has one flag (36).
  std::string ordinary(32 + 1 + 3 + 21 + 5 + 28, '\0');
  auto nested = input;
  for (char device = 0; device <= 4; ++device) {
    for (char play = 0; play <= 8; ++play) {
      for (char model = 0; model <= 3; ++model) {
        ordinary[33] = nested[34] = device;
        ordinary[34] = nested[35] = play;
        ordinary[35] = nested[36] = static_cast<char>(model * 2);
        const bool allowed = device < 4 && (play < 3 || play == 7) && model < 3;
        require(inspectP2225PlayerMovementInputBody(ordinary) ==
                    (allowed ? Movement::Valid : Movement::Unsupported),
                "2193 ordinary movement must use client modes accepted by BDS");
        InventoryRequestObservation observed;
        output = "unchanged";
        require(ConvertP2193GameplayInputToP2225(nested, output, access, &observed) ==
                    (allowed ? Status::Converted : Status::Unsupported) &&
                    (allowed ? output == nested && observed.total == 1 : output == "unchanged" && !observed.total),
                "2193 rejected modes must not publish or observe an embedded request");
      }
    }
  }
  ordinary[33] = ordinary[34] = 0;
  require(validateP2225OrdinaryPlayerAuthInputBody(ordinary).has_value() &&
              inspectP2225PlayerMovementInputBody(ordinary) == Movement::Unsupported,
          "the factory interaction sentinel is not valid client input");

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

void checkInitialInventory(const P2193PreparedItemRegistry& registry) {
  using Send = P2193WorldSendDisposition;
  using Delivery = P2168InventoryDelivery;
  struct Stored {
    P2193WorldRoute route;
    std::string bytes;
    std::string_view body() const { return bytes; }
  };
  using Pending = P2168InventoryBootstrap<Stored, P2193ItemBinding>;
  constexpr auto start = DescribeP2193WorldPacket(11);
  constexpr auto items = DescribeP2193WorldPacket(162);
  constexpr auto contents = DescribeP2193WorldPacket(49);
  constexpr auto slot = DescribeP2193WorldPacket(50);
  constexpr auto response = DescribeP2193WorldPacket(148);
  constexpr auto transaction = DescribeP2193WorldPacket(30);
  const auto decisions = std::string("\2\1\15\0\0\17\1\0"sv);
  const auto clear = std::string("\x77"sv) + std::string(11, '\0');
  const auto snapshot = [](int item) {
    return std::string("\0\2"sv) + fixtures::equipmentItem(item) + std::string(18, '\0');
  };
  P2193WorldPublication world;
  Pending pending;
  require(!world.allowsEarlyInventory(contents, true), "no initial inventory before StartGame");
  P2193PreparedWorldPayload game{.announcedRuntimeId = 42};
  require(world.commit(start, true, world.select(start, true), game) == Send::Forward &&
              world.allowsEarlyInventory(contents, true) && !world.allowsEarlyInventory(contents, false) &&
              !world.allowsEarlyInventory(items, true), "initial inventory must be gated by the world");
  const auto enqueue = [&](P2193WorldRoute route, std::string body) {
    require(world.outbound()->allowsEarlyInventory(route, true), "not inventory feedback");
    auto packet = std::make_unique<Stored>(Stored{route, std::move(body)});
    Pending::BindingPtr binding;
    const auto status = InspectP2193InitialInventory(route, packet->body());
    return pending.route(status, packet, binding);
  };
  require(enqueue(response, decisions) == Delivery::kImmediate &&
              enqueue(transaction, std::string(4, '\0')) == Delivery::kImmediate &&
              enqueue(response, decisions.substr(0, 7)) == Delivery::kRejected,
          "independent decisions may precede the first held snapshot");
  require(enqueue(contents, snapshot(883)) == Delivery::kDeferred &&
              enqueue(slot, clear) == Delivery::kDeferred && enqueue(response, decisions) == Delivery::kDeferred,
          "inventory decisions must not overtake a waiting snapshot or slot");
  P2193WorldPublication::Draft root;
  auto* staged = world.stage(items, root);
  P2193PreparedWorldPayload directory{.itemRegistry = registry.binding};
  require(staged && staged->commit(items, true, staged->select(items, true), directory) == Send::Forward &&
              pending.beginRegistrySend() && !world.itemBinding() && !pending.ready() &&
              enqueue(slot, std::string("\0\5\0\0"sv) + fixtures::equipmentItem(883)) == Delivery::kDeferred,
          "nested slot must follow the queued packets until directory return");
  const auto binding = staged->itemBinding();
  const auto first = pending.advanceRegistrySend(binding);
  const auto* batch = std::get_if<Pending::Batch>(&first);
  require(batch && batch->size() == 4 && enqueue(slot, clear) == Delivery::kDeferred,
          "nested sends must stay behind the entire detached batch");
  const auto project = [&](const Stored& saved, std::uint32_t expected, const std::string& bytes) {
    const auto update = PrepareP2193WorldPayload(saved.route, saved.bytes, {42, binding.get()});
    require(saved.route.wireId == expected && update.disposition == Send::Forward && update.bytes == bytes,
            "queued inventory changed order, count or item binding");
  };
  project(*(*batch)[0], 49, snapshot(882));
  project(*(*batch)[1], 50, clear);
  project(*(*batch)[2], 148, decisions);
  project(*(*batch)[3], 50, std::string("\0\5\0\0"sv) + fixtures::equipmentItem(882));
  const auto second = pending.advanceRegistrySend(binding);
  batch = std::get_if<Pending::Batch>(&second);
  require(batch && batch->size() == 1, "lost inventory reentry during flush");
  project(*batch->front(), 50, clear);
  Pending successor;
  P2193WorldPublication replacement;
  require(!replacement.publish(root) && !replacement.discard(root) &&
              std::holds_alternative<Pending::Rejected>(successor.advanceRegistrySend(binding)) &&
              successor.beginRegistrySend() &&
              std::holds_alternative<Pending::Published>(successor.advanceRegistrySend(binding)),
          "a replacement record must not acquire the previous generation's pending packets");
  require(std::holds_alternative<Pending::Published>(pending.advanceRegistrySend(binding)) &&
              world.publish(root) && world.itemBinding() == pending.binding() && pending.ready(),
          "publish one binding only after all initial updates have drained");
}

void checkItemUse(const P2193ItemBinding& binding) {
  unsigned worldReads = 0;
  const P2193InteractionAccess access{binding, {}, [&](const auto&) -> std::optional<std::uint32_t> {
    ++worldReads;
    return std::nullopt;
  }};
  constexpr auto use = "\x02\x02\x04\x80\x01\x06\x07\x01\0"sv;
  const auto vectorsAndStack = std::string(32, '\0');
  std::string block;
  wire::appendVarUInt32(block, 0xdbf44120U);
  const auto source = std::string(use) + vectorsAndStack + block + std::string("\1\1"sv);
  auto target = std::string(use) + vectorsAndStack + std::string("\0\1\1"sv);
  target[6] = '\xff';
  std::string output;
  require(ConvertP2193TransactionToP2225(std::string("\0\0\2\0"sv) + source, output, access) == Status::Converted &&
              output == std::string("\0\0\2\0"sv) + target && !worldReads,
          "2193 ClickAir clears nonzero block and face placeholders without a world read");
  const auto prefix = std::string(8 * 4, '\0') + std::string("\1\x44\1\0\0"sv) +
      std::string(21, '\0') + '\1' + std::string(3, '\0');
  const auto suffix = std::string(32, '\0');
  require(ConvertP2193GameplayInputToP2225(prefix + source + suffix, output, access) == Status::Converted &&
              output == prefix + target + suffix && !worldReads,
          "2193 PlayerAuthInput translates the same embedded interaction");
  const auto actor = std::string("\0\0\3\0\52\2\1"sv);
  const auto releasePrefix = std::string("\0\0\4\0\2\1"sv);
  require(ConvertP2193TransactionToP2225(actor + vectorsAndStack, output, access) == Status::Converted &&
              output == actor + '\0' + vectorsAndStack,
          "2193 actor interaction preserves slot -1 and supplies a main-hand selector");
  for (auto stack : {"\0\0\1\0\0\0\0\0"sv, "\0\0\0\0\7\0\0\0"sv,
                     "\0\0\0\0\0\1\5\0\0"sv, "\0\0\0\0\0\0\0\1\52"sv}) {
    const auto click = std::string(use) + std::string(stack) + std::string(27, '\0');
    output = "unchanged";
    for (const auto& body : {std::string("\0\0\2\0"sv) + click, actor + std::string(stack) + std::string(24, '\0'),
                             releasePrefix + std::string(stack) + std::string(12, '\0')}) {
      require(ConvertP2193TransactionToP2225(body, output, access) == Status::Unsupported &&
                  ConvertP2193TransactionToP2225(body.substr(0, body.size() - 1), output, access) == Status::Malformed &&
                  output == "unchanged", "2193 slot -1 requires an empty stack and a complete transaction");
    }
    require(ConvertP2193GameplayInputToP2225(prefix + click + suffix, output, access) == Status::Unsupported &&
                ConvertP2193GameplayInputToP2225(prefix + click.substr(0, click.size() - 1), output, access) ==
                    Status::Malformed && output == "unchanged",
            "2193 embedded slot -1 requires an empty stack and a complete use tail");
  }
  for (char action : {'\0', '\2'}) {
    const auto release = std::string("\0\0\4\0"sv) + action + '\1' + std::string(20, '\0');
    require(ConvertP2193TransactionToP2225(release, output, access) == Status::Converted &&
                output == release + '\0' && !worldReads,
            "2193 Release/Consume preserve the empty-hand slot and supply native hand selector");
  }
  require(ConvertP2225CompletedUsingItemToP2193("\x73\3\1\0\0\0"sv, output, binding) == Status::Converted &&
              output == "\x72\3\1\0\0\0"sv &&
              ConvertP2225ActorEventToP2193("\1\x45\4\0"sv, output, binding) == Status::Converted &&
              output == "\1\x45\4\0"sv, "2193 preserves item completion and stack merge feedback");
}

void checkInteractionReplies(const P2193ItemBinding& binding) {
  using fixtures::equipmentItem;
  using Send = P2193WorldSendDisposition;
  const auto project = [&](const std::string& body) {
    return PrepareP2193WorldPayload(DescribeP2193WorldPacket(30), body, {42, &binding});
  };
  const auto check = [&](const std::string& native, const std::string& expected) {
    const auto sent = project(native);
    require(sent.disposition == Send::Forward && sent.bytes == expected,
            "2193 interaction reply lost its item, hand or movement fields");
    std::string target = "unchanged";
    for (std::size_t n = 0; n < native.size(); ++n)
      require(ConvertP2225InventoryTransactionToP2193(std::string_view(native).substr(0, n), target, binding) ==
                  Status::Malformed && target == "unchanged", "truncated interaction reply was published");
    require(project(native + 'x').disposition == Send::Reject, "interaction reply with trailing bytes was accepted");
  };
  const auto skip = [&](const std::string& native) {
    const auto sent = project(native);
    require(sent.disposition == Send::Skip && sent.bytes.empty(), "unrepresentable interaction reply escaped");
  };
  const auto vectors = std::string(24, '\0');
  const auto click = std::string("\0\0\2\0\0\1\4\7\6\3\14"sv);
  const auto block = std::string("\xfb\xd0\x48\1\0"sv);
  const auto projectedBlock = std::string("\xdc\xdc\xec\x98\x0e\1\0"sv);
  for (char hand : {'\0', '\1'}) {
    check(click + hand + equipmentItem(883) + vectors + block,
          click + hand + equipmentItem(882) + vectors + projectedBlock);
  }
  skip(click + '\2' + equipmentItem(883) + vectors + block);
  skip(click + '\0' + equipmentItem(791) + vectors + block);
  skip(click + '\0' + equipmentItem(883) + vectors + std::string("\xff\xff\xff\xff\x0f\0\0"sv));
  skip('\3' + click.substr(1) + '\0' + equipmentItem(883) + vectors + block);
  const auto attack = std::string("\0\0\3\0\x82\1\2\14"sv);
  check(attack + '\0' + equipmentItem(883) + vectors, attack + equipmentItem(882) + vectors);
  skip(attack + '\1' + equipmentItem(883) + vectors);
  skip(std::string("\0\0\3\0\0\2\14\0"sv) + equipmentItem(883) + vectors);
  const auto release = std::string("\0\0\4\0\2\14"sv);
  check(release + equipmentItem(883) + vectors.substr(12) + '\0',
        release + equipmentItem(882) + vectors.substr(12));
  skip(release + equipmentItem(883) + vectors.substr(12) + '\1');
}

void checkLevelEventFeedback(const P2193PreparedItemRegistry& registry) {
  using Send = P2193WorldSendDisposition;
  constexpr bool packsConfirmed = true;
  constexpr auto start = DescribeP2193WorldPacket(11);
  constexpr auto items = DescribeP2193WorldPacket(162);
  constexpr auto event = DescribeP2193WorldPacket(25);
  static_assert(!IsP2193WorldContentNotification(25) && event.requirement == P2193WorldRequirement::Feedback);
  const auto position = std::string(12, '\0');
  const auto crack = std::string("\x9c\x80\x02") + position;
  const auto apple = crack + "\x80\x80\x98\x37"; // 883
  const auto destroy = std::string("\xa2\x1f") + position;
  P2193WorldPublication world;
  P2193PreparedWorldPayload startGame{.announcedRuntimeId = 42};
  require(world.select(event, packsConfirmed).disposition == Send::Skip &&
              world.commit(start, packsConfirmed, world.select(start, packsConfirmed), startGame) == Send::Forward &&
              world.select(event, false).disposition == Send::Skip,
          "level events require both StartGame and confirmed packs");
  const auto early = world.select(event, packsConfirmed);
  // DestroyBlock carries a signed redstone-wire network ID, independent of the item registry.
  auto block = PrepareP2193WorldPayload(event, destroy + "\xf6\xa1\x91\x01", {});
  require(early.disposition == Send::Forward && !early.itemBinding &&
              block.disposition == Send::Forward && block.bytes == destroy + "\xc7\xc6\xa6\xce\x03" &&
              world.commit(event, packsConfirmed, early, block) == Send::Forward &&
              PrepareP2193WorldPayload(event, apple, {}).disposition == Send::Skip,
          "before the item registry, project block particles and omit item particles");

  P2193PreparedWorldPayload itemRegistry{.itemRegistry = registry.binding};
  require(world.commit(items, packsConfirmed, world.select(items, packsConfirmed), itemRegistry) == Send::Forward &&
              world.commit(event, packsConfirmed, early, block) == Send::Skip,
          "publishing the registry invalidates unbound level event selections");
  const auto selected = world.select(event, packsConfirmed);
  const P2193WorldCodecInputs inputs{.itemBinding = selected.itemBinding.get()};
  auto mapped = PrepareP2193WorldPayload(event, apple, inputs);
  require(selected.disposition == Send::Forward && selected.itemBinding == registry.binding &&
              mapped.disposition == Send::Forward && mapped.bytes == crack + "\x80\x80\x90\x37" &&
              world.commit(event, packsConfirmed, selected, mapped) == Send::Forward,
          "2193 must project the apple particle from 883 to the advertised 882");
  for (const auto& invalid : {crack + "\x80\x80\xb8\x31", apple + '\0', apple.substr(0, apple.size() - 1)}) {
    const auto omitted = PrepareP2193WorldPayload(event, invalid, inputs);
    require(omitted.disposition == Send::Skip && omitted.bytes.empty(),
            "source-only 791 and malformed particles must not emit a partial level event");
  }

  P2193WorldPublication replacement;
  P2193PreparedWorldPayload nextRegistry{.itemRegistry = makeFixtureRegistry().binding};
  require(replacement.commit(start, packsConfirmed, replacement.select(start, packsConfirmed), startGame) ==
              Send::Forward &&
              replacement.commit(items, packsConfirmed, replacement.select(items, packsConfirmed), nextRegistry) ==
                  Send::Forward &&
              replacement.itemBinding() != selected.itemBinding &&
              replacement.commit(event, packsConfirmed, selected, mapped) == Send::Skip,
          "another registry cannot publish an item particle prepared for the previous binding");
}

void checkWorldPublication(const P2193PreparedItemRegistry& registry) {
  using Disposition = P2193WorldSendDisposition;
  constexpr bool packsPending = false;
  constexpr bool packsConfirmed = true;
  constexpr auto start = DescribeP2193WorldPacket(11);
  constexpr auto items = DescribeP2193WorldPacket(162);
  constexpr auto biomes = DescribeP2193WorldPacket(122);
  constexpr auto spawn = DescribeP2193WorldPacket(2);
  constexpr auto transaction = DescribeP2193WorldPacket(30);
  constexpr auto recipes = DescribeP2193WorldPacket(52);
  constexpr auto unlocks = DescribeP2193WorldPacket(199);

  P2193WorldPublication world;
  const auto startSend = world.select(start, packsConfirmed);
  require(world.select(start, packsPending).disposition == Disposition::Reject &&
              startSend.disposition == Disposition::Forward &&
              world.select(items, packsConfirmed).disposition == Disposition::Reject &&
              world.select(transaction, packsConfirmed).disposition == Disposition::Skip &&
              world.select(recipes, packsConfirmed).disposition == Disposition::Skip,
          "pack stack confirmation gates StartGame and inventory traffic follows it");
  P2193PreparedWorldPayload unchanged;
  P2193PreparedWorldPayload zeroRuntime{.announcedRuntimeId = 0};
  P2193PreparedWorldPayload startGame{.announcedRuntimeId = 42};
  {
    P2193WorldPublication committed, replacement;
    P2193WorldPublication::Draft aborted, root, nested;
    auto* first = committed.stage(start, aborted);
    require(first && first->commit(start, packsConfirmed, startSend, startGame) == Disposition::Forward &&
                !committed.startGameForwarded() && committed.outbound()->startGameRuntimeId() == 42,
            "only the outbound writer may see the pending runtime id");
    committed.discard(aborted);
    require(!committed.startGameForwarded() && committed.outbound() == &committed,
            "a throwing writer cannot publish or poison a later attempt");
    auto* pending = committed.stage(start, root);
    require(pending && pending->commit(start, packsConfirmed, startSend, startGame) == Disposition::Forward &&
                !replacement.publish(root) && !committed.publish(aborted),
            "a replacement record and a stale completion cannot accept this draft");
    committed.discard(aborted);
    bool isolated = false;
    std::thread other([&] {
      P2193WorldPublication::Draft foreign;
      isolated = !committed.outbound() && !committed.stage(items, foreign) && !committed.publish(root);
    });
    other.join();
    require(isolated, "a concurrent sender cannot observe or publish the pending world");
    P2193PreparedWorldPayload registryBody{.itemRegistry = registry.binding};
    require(committed.stage(items, nested) == pending && !nested &&
                pending->commit(items, packsConfirmed, pending->select(items, packsConfirmed), registryBody) ==
                    Disposition::Forward &&
                committed.outbound()->select(recipes, packsConfirmed).itemBinding == registry.binding &&
                committed.stage(biomes, nested) == pending && !nested &&
                pending->commit(biomes, packsConfirmed, pending->select(biomes, packsConfirmed), unchanged) ==
                    Disposition::Forward &&
                !committed.itemBinding() && !committed.biomesForwarded() &&
                committed.publish(root) && !committed.publish(root) &&
                committed.itemBinding() == registry.binding && committed.biomesForwarded(),
            "synchronous dependents publish together exactly once after the outer native return");
  }
  require(world.commit(start, packsConfirmed, startSend, unchanged) == Disposition::Reject &&
              world.commit(start, packsConfirmed, startSend, zeroRuntime) == Disposition::Reject &&
              !world.startGameForwarded() &&
              world.commit(start, packsConfirmed, startSend, startGame) == Disposition::Forward &&
              world.startGameForwarded() && world.startGameRuntimeId() == 42,
          "commit the announced runtime ID before releasing dependent packets");
  startGame.announcedRuntimeId = 43;
  require(world.commit(start, packsConfirmed, startSend, startGame) == Disposition::Reject &&
              world.startGameRuntimeId() == 42,
          "an already-prepared StartGame cannot replace the published identity");

  const auto early = world.select(transaction, packsConfirmed);
  require(early.disposition == Disposition::Forward && !early.itemBinding,
          "valid empty transactions may precede the published item registry");
  require(world.select(recipes, packsConfirmed).disposition == Disposition::Skip &&
              world.select(unlocks, packsConfirmed).disposition == Disposition::Skip &&
              world.select(biomes, packsConfirmed).disposition == Disposition::Reject,
          "bind-dependent packets and biomes require the item registry");
  const auto registrySend = world.select(items, packsConfirmed);
  P2193PreparedWorldPayload itemRegistry{.itemRegistry = registry.binding};
  require(world.commit(items, packsConfirmed, registrySend, unchanged) == Disposition::Reject &&
              world.commit(items, packsConfirmed, registrySend, itemRegistry) == Disposition::Forward &&
              world.itemBinding() == registry.binding,
          "pre-send registry publication requires a prepared binding");
  require(world.select(items, packsConfirmed).disposition == Disposition::Reject &&
              world.select(start, packsConfirmed).disposition == Disposition::Reject &&
              world.commit(transaction, packsConfirmed, early, unchanged) == Disposition::Skip,
          "duplicates and the unbound in-flight transaction cannot replace current state");
  require(world.select(unlocks, packsPending).disposition == Disposition::Skip &&
              world.select(recipes, packsConfirmed).itemBinding == registry.binding &&
              world.select(unlocks, packsConfirmed).itemBinding == registry.binding,
          "recipe traffic needs pack, StartGame and item binding state before either biome or spawn");
  require(world.select(spawn, packsConfirmed).disposition == Disposition::Reject &&
              world.commit(biomes, packsConfirmed, world.select(biomes, packsConfirmed), unchanged) ==
                  Disposition::Forward &&
              world.biomesForwarded() && !world.spawnForwarded(),
          "spawn is available once the biome catalogue is published");
  auto spawnPayload = PrepareP2193WorldPayload(spawn, std::string("\0\0\0\x03", 4), {});
  const auto spawnSend = world.select(spawn, packsConfirmed);
  require(world.reserveSpawnSend() == Disposition::Forward, "reserve first native Spawn attempt");
  world.releaseSpawnSend();
  require(!world.spawnForwarded() && world.select(spawn, packsConfirmed).disposition == Disposition::Forward,
          "aborted native Spawn leaves gameplay gated and permits a fresh attempt");
  require(spawnPayload.disposition == Disposition::Forward &&
              PrepareP2193WorldPayload(spawn, "wrong body", {}).disposition == Disposition::Reject &&
              world.reserveSpawnSend() == Disposition::Forward &&
              world.reserveSpawnSend() == Disposition::Skip && !world.spawnForwarded() &&
              world.commit(spawn, packsConfirmed, spawnSend, spawnPayload) == Disposition::Forward &&
              world.spawnForwarded(),
          "coalesce overlapping Spawn sends and publish only on explicit completion");
  world.releaseSpawnSend();
  require(world.reserveSpawnSend() == Disposition::Forward, "allow a later independent Spawn send");
  world.releaseSpawnSend();

  const P2193WorldPublication replacement;
  require(!replacement.startGameForwarded() && replacement.startGameRuntimeId() == 0 &&
              !replacement.itemBinding() && !replacement.biomesForwarded() && !replacement.spawnForwarded() &&
              replacement.select(recipes, packsConfirmed).disposition == Disposition::Skip,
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
  checkLevelEventFeedback(registry);
  checkWorldPublication(registry);
  checkInventoryDecisionProjection(registry);
  checkInitialInventory(registry);
  const auto& binding = *registry.binding;
  {
    using Actor = P2225ActorDataConversionStatus;
    const auto expected = fixtures::playerWithBlockSeat({}, 882);
    std::string converted;
    for (char pose : {0, 1, 2}) {
      const auto player = fixtures::playerWithBlockSeat(fixtures::blockSeat(pose));
      require(ConvertP2225AddPlayerToP2193(player, converted, binding) == Actor::Converted &&
              converted == expected, "2193 lost seated player or device suffix");
    }
    require(ConvertP2225AddPlayerToP2193(fixtures::playerWithBlockSeat(fixtures::blockSeat(3)),
              converted, binding) == Actor::Malformed && converted == expected, "2193 accepted invalid pose");
  }
  {
    using Send = P2193WorldSendDisposition;
    using fixtures::equipmentItem;
    const auto remote = [&](unsigned id, std::string body, std::uint64_t recipient) {
      return PrepareP2193WorldPayload(DescribeP2193WorldPacket(id), std::move(body), {recipient, &binding});
    };
    const auto visitor = fixtures::playerWithBlockSeat(fixtures::blockSeat(1), 791);
    const auto spawn = remote(12, visitor, 42);
    require(spawn.disposition == Send::Forward && spawn.bytes == fixtures::playerWithBlockSeat({}, 0),
            "2193 must keep the player when the held item is newer");
    const auto held = '\5' + equipmentItem(791) + std::string("\3\3\0", 3);
    const auto hand = remote(31, held, 42);
    require(hand.disposition == Send::Forward && hand.bytes == '\5' + equipmentItem(0) + held.substr(20) &&
            remote(31, held, 5).disposition != Send::Forward &&
            remote(31, held, 0).disposition != Send::Forward &&
            remote(31, held + 'x', 42).disposition == Send::Reject,
            "2193 visual equipment must never overwrite self, unknown or malformed equipment");
    const auto armor = remote(32, '\5' + equipmentItem(791) + equipmentItem(883) + std::string(24, '\0'), 42);
    require(armor.disposition == Send::Forward &&
            armor.bytes == '\5' + equipmentItem(0) + equipmentItem(882) + std::string(24, '\0'),
            "2193 lost a representable slot after an unrepresentable slot");
  }
  checkRequestObservation(binding);
  checkItemUse(binding);
  checkInteractionReplies(binding);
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
