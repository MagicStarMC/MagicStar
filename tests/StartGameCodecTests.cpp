#include "MagicStar/PacketAdapters/Preview/PreviewStartup.h"
#include "MagicStar/PacketAdapters/P2168/P2168StartGame.h"
#include "MagicStar/PacketAdapters/P2193/P2193InitialWorld.h"
#include "MagicStar/PacketAdapters/P2259/P2259World.h"

#include <stdexcept>
#include <string>
#include <string_view>

namespace magicstar::tests {

namespace {

using namespace packet_adapters;
using namespace std::string_literals;
using Status = StartGameConversionStatus;

struct StartGameFixture {
  std::string before_migration;
  std::string before_checksum;
  std::size_t definitions_in_world{};
  std::string after_checksum;
  std::string join;
  std::string ids;
};

StartGameFixture makeFixture() {
  StartGameFixture fixture;
  fixture.before_migration = "\x81\x01\x82\x01\x04"s;
  fixture.before_migration += "\0\0\x80\x3f\0\0\0\x80"s;
  fixture.before_migration.append(12, '\0');
  fixture.before_migration += "ABCDEFGH\x12\x05"s;
  fixture.before_migration += "\x01" "c\x01\x04\x02\x01"s;
  fixture.before_migration += "\x02\x03\xff\x01\xc7\x01\x00\x00\x01\x01"s;

  auto& world = fixture.before_checksum;
  world = "\x01\x02\x01\x03" "edu"s;
  world.append(15, '\0');  // Weather, multiplayer, broadcasts and pack flags
  world += "\x04\x01" "a\x01\x00\x01" "b\x00\x01\x01"s;
  world += "\x01" "c\x01\x02\xfe\xff\xff\xff"s;
  world += "\x01" "d\x00\x03\x00\x00\x00\x80"s;
  world += "\x01\x00\x00\x00\x03" "exp\x01"s;
  world.append(18, '\0');  // Experiment flags, permissions and template settings
  world += "\x01*"s;
  world.append(11, '\0');  // Limited world, New Nether and education URI
  world += "\x01\x00\x02\x01\x03\x01"s;
  world += "\x05level\x05World\x03id!\x01\x06\x01"s;
  world += "12345678\x01"s;
  fixture.definitions_in_world = world.size();
  world += "\x00\x03" "mpc\x01\x02v!\x0a\x00\x00"s;

  fixture.after_checksum = std::string(16, 'T') + "\x01\x01\x00"s;
  auto& join = fixture.join;
  join = "\x01\x01"s + std::string(16, 'E') + "\x01" "e\x01"s;
  join += std::string(16, 'W') + "\x01\x01w\x01" "c\x01"s;
  join += std::string(16, 'X') + "\x01\x01y\x00\x01\x01s\x01t\x01"s;
  fixture.ids = "\x01s\x01g\x01w\x01o"s;
  return fixture;
}

void require(bool condition, const char* message) {
  if (!condition) throw std::runtime_error(message);
}

}  // namespace

void runStartGameCodecTests() {
  const auto fixture = makeFixture();
  const auto after_migration =
      fixture.before_checksum + "12345678" + fixture.after_checksum + fixture.join;
  const auto source = fixture.before_migration + '\0' + after_migration +
                      "\x01\x04rich"s + fixture.ids;
  const auto expected2193 =
      fixture.before_migration + after_migration + "\x01\x04rich"s + fixture.ids;
  const auto expected2168 =
      fixture.before_migration + after_migration + "\x00\x00\x04rich"s + fixture.ids;

  detail::StartGameSnapshot snapshot;
  auto disposable = source;
  require(detail::Decode2225StartGame(disposable, snapshot) == Status::Converted,
          "StartGame fixture did not decode");
  disposable.assign(disposable.size(), 'x');
  require(snapshot.entity_unique_id == -65 && snapshot.entity_runtime_id == 130 &&
              snapshot.spawn_y == 255 && snapshot.spawn_z == -100 &&
              snapshot.base_game_version == "*" && snapshot.game_rules.size() == 4 &&
              snapshot.join && snapshot.join->gathering && snapshot.join->store &&
              snapshot.join->presence && snapshot.join->presence->rich_id == "rich",
          "decoded StartGame snapshot lost owned or typed fields");
  require(detail::Decode2225StartGame(source + 'x', snapshot) == Status::InvalidCanonicalBody &&
              snapshot.join->presence->rich_id == "rich",
          "failed decode changed the previous StartGame snapshot");
  const detail::StartGameTargetWorld target{
      snapshot.block_properties, snapshot.checksum, snapshot.client_generation};
  require(detail::Encode2168StartGame(snapshot, target) == expected2168,
          "p2168 direct StartGame encode differed from the golden body");
  require(detail::Encode2193StartGame(snapshot, target) == expected2193,
          "p2193 direct StartGame encode differed from the golden body");

  auto output = "prefix" + source + "suffix";
  require(ConvertP2225StartGameToP2168(std::string_view(output).substr(6, source.size()), output)
              == Status::Converted && output == expected2168,
          "p2168 StartGame partially aliased conversion differed from the golden body");
  output = source;
  require(ConvertP2225StartGameToP2193(output, output) == Status::Converted && output == expected2193,
          "p2193 StartGame fully aliased conversion differed from the golden body");

  P2225StartGameSourceMetadata metadata;
  const auto vanilla2168 = fixture.before_migration + fixture.before_checksum +
      "\x43\x96\x20\xe1\x81\x1e\x30\x28"s + std::string(16, 'T') +
      "\x00\x01\x00"s + fixture.join + "\x00\x00\x04rich"s + fixture.ids;
  require(ConvertP2225StartGameToP2168Vanilla(source, output, metadata) == Status::Converted &&
              output == vanilla2168 && metadata.checksum == 0x3837363534333231ULL &&
              metadata.block_properties == 0 && metadata.hashes && metadata.client_generation &&
              metadata.base_game_version == "*",
          "vanilla p2168 StartGame metadata or wire projection differed from the golden body");

  auto migration = source;
  migration[fixture.before_migration.size()] = 1;
  const auto saved = output;
  require(ConvertP2225StartGameToP2193(migration, output) == Status::UnsupportedWorld &&
              output == saved,
          "p2193 accepted the editor-achievements migration");
  migration[fixture.before_migration.size()] = 2;
  require(ConvertP2225StartGameToP2193(migration, output) == Status::InvalidCanonicalBody &&
              ConvertP2225StartGameToP2168Vanilla(migration, output, metadata)
                  == Status::UnsupportedWorld &&
              output == saved && metadata.checksum == 0x3837363534333231ULL,
          "StartGame migration refusal changed a status, output or source metadata");

  const auto no_rich = fixture.before_migration + '\0' + after_migration + '\0' + fixture.ids;
  require(ConvertP2225StartGameToP2168(no_rich, output) == Status::UnsupportedWorld &&
              output == saved,
          "p2168 accepted a presence payload with no rich ID");
  require(ConvertP2225StartGameToP2193(no_rich, output) == Status::Converted &&
              output == fixture.before_migration + after_migration + '\0' + fixture.ids,
          "p2193 lost a presence payload with no rich ID");

  {
    using namespace preview_startup;
    const auto join_end = source.size() - fixture.ids.size();
    const auto expected_preview = source.substr(0, join_end) + '\0' + fixture.ids;
    std::string projected = "prefix" + source + "suffix";
    require(ProjectStartGame(std::string_view(projected).substr(6, source.size()),
                             WireModel::P2225, WireModel::P2259, projected) ==
                ProjectionStatus::Converted && projected == expected_preview,
            "only add the absent Managed Chat marker before the original telemetry");
    StartGameJoinLayout layout;
    require(InspectStartGame(projected, WireModel::P2259, layout) == StartGameReadStatus::Read &&
                layout.has_join && !layout.managed_chat && layout.common_end == join_end &&
                layout.telemetry_offset == join_end + 1 &&
                ProjectStartGame(projected, WireModel::P2259, WireModel::P2225, projected) ==
                    ProjectionStatus::Converted && projected == source,
            "the preview reader must consume the added marker and restore the unmodified source");
    const auto explicit_disabled = source.substr(0, join_end) + "\x01\x00"s + fixture.ids;
    require(ProjectStartGame(explicit_disabled, WireModel::P2259, WireModel::P2225, projected) ==
                ProjectionStatus::Converted && projected == source,
            "a present but disabled Managed Chat field has the same 2225 projection");
    const auto enabled = source.substr(0, join_end) + "\x01\x01"s + fixture.ids;
    require(ProjectStartGame(enabled, WireModel::P2259, WireModel::P2225, projected) ==
                ProjectionStatus::CannotRepresent && projected == source,
            "enabled Managed Chat cannot be silently removed");
    require(ProjectStartGame(expected_preview + '\0', WireModel::P2259, WireModel::P2225, projected) ==
                ProjectionStatus::InvalidBody && projected == source,
            "invalid preview telemetry must preserve the output");
    const auto no_join = fixture.before_migration + '\0' + fixture.before_checksum + "12345678" +
                         fixture.after_checksum + '\0' + fixture.ids;
    require(ProjectStartGame(no_join, WireModel::P2225, WireModel::P2259, projected) ==
                ProjectionStatus::Converted && projected == no_join &&
                ProjectStartGame(projected, WireModel::P2259, WireModel::P2225, projected) ==
                    ProjectionStatus::Converted && projected == no_join,
            "StartGame without outer JoinInformation must remain byte-identical");

    using WorldStatus = StartGameWorldProjectionStatus;
    const auto world_begin = fixture.before_migration.size() + 1;
    const auto definitions_begin = world_begin + fixture.definitions_in_world;
    const auto checksum_begin = world_begin + fixture.before_checksum.size();
    const auto generation = checksum_begin + 8 + 16;
    {
      // Stand in for the native digest after exercising the real 98-row NBT reader.
      detail::StartGameWriter rows;
      rows.varUInt32(98);
      for (unsigned i = 0; i < 98; ++i) {
        rows.string("x");
        rows.bytes += "\x0a\0\0"s;
      }
      rows.bytes.pop_back();
      rows.byte(8);
      rows.string("p");
      rows.string(std::string(72860 - rows.bytes.size() - 4, 'v'));
      rows.byte(0);
      const auto digest = [](std::string_view) -> std::optional<std::string> {
        return "1e7e585257e8f57e4bf29f8c84f8b43683b007772ace91355302f0a22897d247";
      };
      detail::StartGameSnapshot metadata;
      for (const auto& base : {source, no_join}) {
        auto canonical = base;
        canonical[generation] = 0;
        canonical.replace(checksum_begin, 8, "\xa2\xc9\xa8\x91\x82\x4d\x9b\x44"s);
        canonical.replace(definitions_begin, 1, rows.bytes);
        auto actual = canonical;
        require(p2259::ProjectWorld(actual, metadata, actual, digest) &&
                    metadata.entity_unique_id == -65 && metadata.entity_runtime_id == 130 &&
                    metadata.join.has_value() == (base == source),
                "the live 2259 projection must retain the player and distinguish successive join layouts");
        auto expected = base == source ? expected_preview : no_join;
        expected[generation] = 0;
        expected.replace(checksum_begin, 8, "\x83\x28\xda\x02\xf3\x0a\xd8\x08"s);
        expected.replace(definitions_begin, 1, p2259::BlockDefinitions());
        require(actual == expected && InspectStartGame(actual, WireModel::P2259, layout) == StartGameReadStatus::Read &&
                    layout.has_join == (base == source) && !layout.managed_chat,
                "125 native 26.70 definitions and checksum must leave the rest of StartGame intact");
        require(!p2259::ProjectWorld(canonical, metadata, actual, nullptr) &&
                    !p2259::ProjectWorld(canonical + 'x', metadata, actual, digest) && actual == expected,
                "unverified or malformed worlds never replace the last publication");
      }
    }
    const auto definitions = "\x02\x01z\x0a\x00\x01\x01x\x01\x00\x01" "a\x0a\x00\x00"s;
    const auto with_target_world = [&](std::string body) {
      body[generation] = 0;
      body.replace(checksum_begin, 8, "87654321");
      body.replace(definitions_begin, 1, definitions);
      return body;
    };
    auto reference = no_join;
    reference.replace(checksum_begin + 8, 16, 16, 'R');
    reference.replace(reference.size() - fixture.ids.size(), fixture.ids.size(), 4, '\0');
    reference = with_target_world(reference);
    auto preview_world = explicit_disabled;
    preview_world[fixture.before_migration.size()] = 1;
    auto fixed_world = source;
    fixed_world[fixture.before_migration.size()] = 1;
    require(ProjectStartGame(preview_world, WireModel::P2259, WireModel::P2225, projected) ==
                ProjectionStatus::Converted && projected == fixed_world,
            "shape projection preserves the original registry and editor migration");
    const auto expected_world = with_target_world(fixed_world);
    projected = "left" + preview_world + reference + "right";
    const std::string_view aliased = projected;
    require(ProjectPreviewStartGameTo2225World(aliased.substr(4, preview_world.size()),
                aliased.substr(4 + preview_world.size(), reference.size()), projected) ==
                WorldStatus::Converted && projected == expected_world,
            "world projection with both inputs aliased must change only the three world fields");
    require(detail::Decode2225StartGame(projected, snapshot) == Status::Converted &&
                snapshot.editor_migration == 1 && !snapshot.client_generation && snapshot.hashes &&
                snapshot.block_properties.size() == 2 && snapshot.block_properties[0].name == "z" &&
                snapshot.block_properties[1].name == "a" && snapshot.checksum == 0x3132333435363738ULL &&
                snapshot.template_id[0] == 'T' && snapshot.owner_id == "o",
            "complete fixed decoding must recover the target registry and preserve source metadata");
    require(ProjectPreviewStartGameTo2225World(no_join, reference, projected) == WorldStatus::Converted &&
                projected == with_target_world(no_join),
            "a preview without JoinInformation still needs the target registry");
    projected = "unchanged";
    auto broken_nbt = reference;
    broken_nbt[definitions_begin + 3] = 9;
    auto wrong_mode = no_join;
    wrong_mode[generation + 1] = 0;
    auto reserved_migration = source;
    reserved_migration[fixture.before_migration.size()] = 2;
    auto opaque_preview = preview_world;
    opaque_preview[fixture.before_migration.size()] = 2;
    require(ProjectStartGame(opaque_preview, WireModel::P2259, WireModel::P2225, projected) ==
                ProjectionStatus::Converted && projected == reserved_migration,
            "shape projection must retain previously accepted opaque migration bytes");
    projected = "unchanged";
    require(ProjectPreviewStartGameTo2225World(preview_world + 'x', reference, projected) ==
                WorldStatus::InvalidPreviewBody &&
                ProjectPreviewStartGameTo2225World(opaque_preview, reference, projected) == WorldStatus::InvalidPreviewBody &&
                ProjectPreviewStartGameTo2225World(preview_world, {}, projected) == WorldStatus::Invalid2225Reference &&
                ProjectPreviewStartGameTo2225World(preview_world, broken_nbt, projected) == WorldStatus::Invalid2225Reference &&
                ProjectPreviewStartGameTo2225World(preview_world, reference + 'x', projected) == WorldStatus::Invalid2225Reference &&
                ProjectPreviewStartGameTo2225World(preview_world, reserved_migration, projected) == WorldStatus::Invalid2225Reference &&
                ProjectPreviewStartGameTo2225World(preview_world, wrong_mode, projected) == WorldStatus::IncompatibleBlockIdMode &&
                ProjectPreviewStartGameTo2225World(enabled, reference, projected) == WorldStatus::ManagedChatEnabled &&
                projected == "unchanged",
            "malformed input, missing authority, incompatible block IDs and Managed Chat must refuse atomically");

    auto padded_preview = [&](std::size_t size) {
      std::string body = preview_world.substr(0, preview_world.size() - fixture.ids.size());
      body.append(3, '\0');
      const auto owner_size = static_cast<std::uint32_t>(size - body.size() - 4);
      wire::appendVarUInt32(body, owner_size);
      body.append(owner_size, 'o');
      return body;
    };
    const auto growth = definitions.size() - 1 - 2; // Replace empty list, remove disabled Managed Chat.
    require(ProjectPreviewStartGameTo2225World(padded_preview(kStartGameBodyBudget - growth),
                reference, projected) == WorldStatus::Converted && projected.size() == kStartGameBodyBudget,
            "target definitions may grow a projected body up to the exact budget");
    projected = "unchanged";
    const std::string oversized(kStartGameBodyBudget + 1, '\0');
    require(ProjectPreviewStartGameTo2225World(padded_preview(kStartGameBodyBudget - growth + 1),
                reference, projected) == WorldStatus::CapacityExceeded &&
                ProjectPreviewStartGameTo2225World(oversized, reference, projected) == WorldStatus::CapacityExceeded &&
                ProjectPreviewStartGameTo2225World(preview_world, oversized, projected) == WorldStatus::CapacityExceeded &&
                projected == "unchanged",
            "source, reference and output budgets must be checked before publishing the result");

    const auto owner_length = static_cast<std::uint32_t>(kStartGameBodyBudget - join_end - 7);
    auto filled = source.substr(0, join_end);
    filled.append(3, '\0');
    wire::appendVarUInt32(filled, owner_length);
    filled.append(owner_length, 'a');
    require(filled.size() == kStartGameBodyBudget &&
                InspectStartGame(filled, WireModel::P2225, layout) == StartGameReadStatus::Read &&
                ProjectStartGame(filled, WireModel::P2225, WireModel::P2259, projected) ==
                    ProjectionStatus::CapacityExceeded && projected == "unchanged",
            "adding the marker must respect the output budget even for a valid input");
  }

  for (std::size_t size = 0; size < source.size(); ++size) {
    output = "kept";
    const auto truncated = std::string_view(source).substr(0, size);
    require(ConvertP2225StartGameToP2168(truncated, output) == Status::InvalidCanonicalBody &&
                ConvertP2225StartGameToP2193(truncated, output) == Status::InvalidCanonicalBody &&
                output == "kept",
            "truncated StartGame did not preserve both targets' output");
  }
}

}  // namespace magicstar::tests
