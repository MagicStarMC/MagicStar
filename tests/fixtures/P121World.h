#pragma once

#include "MagicStar/PacketAdapters/P121/P121Bootstrap.h"

namespace magicstar::tests::world121 {
using namespace packet_adapters;
using namespace std::string_literals;

inline std::string canonicalStartGame() {
    detail::StartGameSnapshot snapshot;
    snapshot.base_game_version = "*";
    snapshot.game_version = "1.26.60";
    snapshot.player_property_nbt = "\x0a\0\0"s;
    snapshot.spawn_y = 127; // Zigzag encoding of -64.
    snapshot.hashes = true;
    snapshot.server_id = "server";
    snapshot.world_id = "world";
    snapshot.scenario_id = "scenario";
    snapshot.owner_id = "owner";
    snapshot.level_id = "level";
    snapshot.world_name = "name";
    snapshot.template_content_identity = "template";
    snapshot.rewind_history_size = 20;
    snapshot.server_authoritative_block_breaking = true;
    snapshot.authoritative_sound = true;
    detail::StartGameWriter writer;
    detail::WriteStartGameWorld(writer, snapshot, {{}, 1234, true});
    writer.bytes.insert(46, 1, '\0'); // Native editor migration, after ExportedFromEditor.
    writer.boolean(false);
    detail::WriteStartGameIds(writer, snapshot);
    return writer.bytes;
}

inline const auto kProjectedRegistry = "\x01\x0f" "minecraft:stone\xf6\xff\x01\x04\x0a\0\0"s;
inline const auto kEmbeddedRegistry = "\x01\x0f" "minecraft:stone\xf6\xff\x01"s;
inline const auto kPackUuidWire = "\x07\x06\x05\x04\x03\x02\x01\0\x0f\x0e\x0d\x0c\x0b\x0a\x09\x08"s;
inline const auto kPackUuidText = "\x24" "00010203-0405-0607-0809-0a0b0c0d0e0f"s;
inline const auto kPackFields = "\x03" "1.0\x2a"s + std::string(7, '\0') + "\x01k\0\x01i"s;
inline const auto kPackUrl = "\x15https://example.test/"s;
inline const auto kPackInfo = "\x01\x01\0\x01"s + std::string(16, '\0') + "\x03" "2.0\x01"s +
                       kPackUuidWire + kPackFields + "\0\x01\x01"s + kPackUrl;
inline const auto kPackStack = "\x01\x01"s + kPackUuidText + "\x03" "1.0\0\x01*"s + std::string(5, '\0') + '\1';
inline const auto kBiomes = "\x01\0\0\x01\0\x00\x00\x80\x3f\x00\x00\x00\x3f"s + std::string(12, '\0') +
                    "\0\0\xff\xff\x01\x01\x01\x01\0\0\x02\x06plains\x06" "animal"s;

} // namespace magicstar::tests::world121
