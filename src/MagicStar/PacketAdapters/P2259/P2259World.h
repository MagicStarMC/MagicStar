#pragma once

#include "MagicStar/PacketAdapters/P2259/P2259DefinitionData.h"
#include "MagicStar/PacketAdapters/Preview/PreviewStartup.h"

namespace magicstar::packet_adapters::p2259 {

// BDS 1.26.70.3, vanilla '*' world, hashed block network IDs.
inline constexpr std::uint64_t kRegistryChecksum = 0x08d80af302da2883ULL;

inline const std::string& BlockDefinitions() {
    static const auto encoded = [] {
        detail::StartGameWriter writer;
        writer.varUInt32(std::size(definitions::rows));
        for (const auto& row : definitions::rows) {
            writer.string(row.name);
            writer.bytes.append(definitions::prefixes[row.prefix]);
            writer.bytes.append(row.suffix);
        }
        return std::move(writer.bytes);
    }();
    return encoded;
}

[[nodiscard]] inline bool ProjectWorld(std::string_view body, detail::StartGameSnapshot& metadata,
                                       std::string& output, detail::P2225DefinitionSha256 sha256) {
    if (body.size() > kStartGameBodyBudget) return false;
    detail::StartGameSnapshot snapshot;
    detail::StartGameCursor cursor(body);
    preview_startup::start_game::LayoutReader reader{{snapshot, body}};
    if (detail::Visit2225StartGameThroughJoin(cursor, reader) != StartGameConversionStatus::Converted) return false;
    const auto joinEnd = cursor.offset();
    if (!detail::ReadCompleteStartGameTelemetry(cursor, snapshot) || snapshot.chat_restriction > 2 ||
        !snapshot.hashes || snapshot.client_generation || snapshot.base_game_version != "*" ||
        snapshot.editor_migration != 0 || snapshot.checksum != 0x449b4d8291a8c9a2ULL) return false;

    const auto& world = reader.world;
    const auto source = body.substr(world.definitions_begin, world.definitions_end - world.definitions_begin);
    if (source.size() != 72860 || source.front() != 98 || !sha256 || sha256(source) !=
        "1e7e585257e8f57e4bf29f8c84f8b43683b007772ace91355302f0a22897d247") return false;
    const auto& blocks = BlockDefinitions();
    const auto size = body.size() - source.size() + blocks.size() + snapshot.join.has_value();
    if (size > kStartGameBodyBudget) return false;

    detail::StartGameWriter target;
    auto& bytes = target.bytes;
    bytes.reserve(size);
    bytes.append(body.substr(0, world.definitions_begin));
    bytes.append(blocks);
    bytes.append(body.substr(world.definitions_end, world.checksum - world.definitions_end));
    target.little64(kRegistryChecksum);
    const auto afterChecksum = world.checksum + sizeof(kRegistryChecksum);
    bytes.append(body.substr(afterChecksum, joinEnd - afterChecksum));
    if (snapshot.join) target.boolean(false); // The backend has no managed chat session.
    bytes.append(body.substr(joinEnd));
    metadata = std::move(snapshot);
    output.swap(bytes);
    return true;
}

} // namespace magicstar::packet_adapters::p2259
