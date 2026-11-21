#include "MagicStar/PacketAdapters/p2168_start_game.h"
#include "MagicStar/PacketAdapters/p2193_initial_world.h"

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
  world += "12345678\x01\x00\x03" "mpc\x01\x02v!\x0a\x00\x00"s;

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
