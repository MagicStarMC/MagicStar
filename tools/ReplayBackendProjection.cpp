#include "ReplayPlayerIngress.h"

#include "MagicStar/PacketAdapters/Preview/PreviewBackendProjection.h"
#include "MagicStar/PacketAdapters/P2225/P2225ItemRegistry.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace magicstar::packet_adapters;
using namespace magicstar::packet_adapters::preview_backend;
using namespace magicstar::replay;

ProtocolId ReadProtocolId(std::string_view text) {
    ProtocolId protocol = 0;
    const auto end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, protocol);
    if (parsed.ec != std::errc{} || parsed.ptr != end || protocol <= 0)
        throw std::runtime_error("expected a positive protocol ID");
    return protocol;
}

const char* RouteName(PacketRoute route) {
    switch (route) {
    case PacketRoute::ModeledBody: return "modeled_body";
    case PacketRoute::NativeNegotiation: return "native_negotiation";
    case PacketRoute::SourceOnlyPacket: return "source_only_packet";
    case PacketRoute::TargetOnlyPacket: return "target_only_packet";
    case PacketRoute::OutsideModeledDelta: return "outside_modeled_delta";
    case PacketRoute::UnsupportedDirection: return "unsupported_direction";
    case PacketRoute::UnsupportedProtocolPair: return "unsupported_protocol_pair";
    }
    throw std::logic_error("unknown backend projection route");
}

void ListRoutes() {
    constexpr auto fixed = static_cast<ProtocolId>(preview_wire::WireModel::P2225);
    constexpr auto preview = static_cast<ProtocolId>(preview_wire::WireModel::P2259);
    constexpr std::array orders{ProtocolPair{fixed, preview}, ProtocolPair{preview, fixed}};
    std::cout << '[';
    const char* separator = "";
    for (const auto order : orders) {
        for (PacketId packet = 0; packet < 1024; ++packet) {
            const auto c2s = ClassifyPacket({PacketDirection::ClientToServer, order, packet});
            const auto s2c = ClassifyPacket({PacketDirection::ServerToClient, order, packet});
            if (c2s == PacketRoute::OutsideModeledDelta && s2c == PacketRoute::OutsideModeledDelta) continue;

            std::cout << separator << "{\"source_protocol\":" << order.source
                      << ",\"target_protocol\":" << order.target << ",\"packet_id\":" << packet
                      << ",\"C2S\":\"" << RouteName(c2s) << "\",\"S2C\":\"" << RouteName(s2c) << "\"}";
            separator = ",";
        }
    }
    std::cout << "]\n";
}

const char* BodyStatusName(preview_wire::BodyDisposition disposition) {
    using Status = preview_wire::BodyDisposition;
    switch (disposition) {
    case Status::Accepted: return "accepted";
    case Status::InvalidBody: return "invalid_body";
    case Status::CannotRepresent: return "cannot_represent";
    case Status::CapacityExceeded: return "capacity_exceeded";
    }
    throw std::logic_error("unknown backend body status");
}

using RegistryEntry = detail::P2225ItemRegistryEntryView;

std::vector<RegistryEntry> ReadRegistry(std::string_view body, std::string_view side) {
    std::vector<RegistryEntry> entries;
    const auto status = detail::ReadP2225ItemRegistry(body, entries);
    if (status == ItemRegistryStatus::TooLarge)
        throw std::runtime_error(std::string(side) + " item registry exceeds the entry budget");
    if (status != ItemRegistryStatus::Converted)
        throw std::runtime_error(std::string(side) + " item registry body is malformed");
    for (const auto& entry : entries) {
        if (entry.name.empty() || entry.item_id == 0)
            throw std::runtime_error(std::string(side) + " item registry has an empty name or reserved ID");
    }
    return entries;
}

// Always preserve the exact wire name, including bytes that cannot be printed as JSON text.
void WriteRegistryName(std::string_view name) {
    const bool printable = std::ranges::all_of(name, [](unsigned char byte) {
        return byte >= 0x20 && byte <= 0x7e;
    });
    if (printable) {
        std::cout << "\"name\":" << std::quoted(name);
    } else {
        std::cout << "\"name_hex\":\"" << Hex(name) << '"';
    }
}

void CompareRegistries(const char* sourcePath, const char* targetPath) {
    const auto sourceBody = ReadBody(sourcePath, kItemRegistryBodyBudget, "source item registry");
    const auto targetBody = ReadBody(targetPath, kItemRegistryBodyBudget, "target item registry");
    const auto source = ReadRegistry(sourceBody, "source");
    const auto target = ReadRegistry(targetBody, "target");

    struct RegistryMatch {
        const RegistryEntry* source = nullptr;
        const RegistryEntry* target = nullptr;
    };
    std::map<std::string_view, RegistryMatch> byName;
    std::map<std::int16_t, RegistryMatch> byId;
    for (const auto& entry : source) {
        byName[entry.name].source = &entry;
        byId[entry.item_id].source = &entry;
    }
    for (const auto& entry : target) {
        byName[entry.name].target = &entry;
        byId[entry.item_id].target = &entry;
    }

    std::cout << "{\"packet_id\":162,\"wire_model\":\"2225_item_registry\""
              << ",\"source_count\":" << source.size()
              << ",\"target_count\":" << target.size()
              << ",\"matched_names\":" << source.size() + target.size() - byName.size()
              << ",\"changes\":[";
    const char* separator = "";
    for (const auto& [name, match] : byName) {
        const bool both = match.source && match.target;
        const bool component = both && match.source->component_based != match.target->component_based;
        const bool version = both && match.source->version != match.target->version;
        const bool nbt = both && match.source->raw_nbt != match.target->raw_nbt;
        if (both && match.source->item_id == match.target->item_id && !component && !version && !nbt) continue;

        std::cout << separator << '{';
        separator = ",";
        WriteRegistryName(name);
        std::cout << ",\"source_id\":";
        if (match.source) std::cout << match.source->item_id;
        else std::cout << "null";
        std::cout << ",\"target_id\":";
        if (match.target) std::cout << match.target->item_id;
        else std::cout << "null";
        if (both) {
            std::cout << ",\"component_flag_changed\":" << (component ? "true" : "false")
                      << ",\"version_changed\":" << (version ? "true" : "false")
                      << ",\"nbt_bytes_changed\":" << (nbt ? "true" : "false");
        }
        std::cout << '}';
    }

    std::cout << "],\"reused_ids\":[";
    separator = "";
    for (const auto& [id, match] : byId) {
        if (!match.source || !match.target || match.source->name == match.target->name) continue;
        std::cout << separator << "{\"id\":" << id << ",\"source\":{";
        separator = ",";
        WriteRegistryName(match.source->name);
        std::cout << "},\"target\":{";
        WriteRegistryName(match.target->name);
        std::cout << "}}";
    }
    std::cout << "]}\n";
}

} // namespace

int main(int argc, char** argv) try {
    if (argc > 1 && std::string_view(argv[1]) == "list-routes") {
        if (argc != 2) {
            std::cerr << "Usage: replay_backend_projection list-routes\n";
            return 2;
        }
        ListRoutes();
        return 0;
    }
    if (argc > 1 && std::string_view(argv[1]) == "compare-item-registry") {
        if (argc != 4) {
            std::cerr << "Usage: replay_backend_projection compare-item-registry SOURCE_162.bin TARGET_162.bin\n";
            return 2;
        }
        CompareRegistries(argv[2], argv[3]);
        return 0;
    }
    ProtocolPair protocols{};
    if (argc > 1 && std::string_view(argv[1]) == "project") {
        if (argc != 7) {
            std::cerr << "Usage: replay_backend_projection project SOURCE_PROTOCOL TARGET_PROTOCOL C2S|S2C PACKET_ID BODY.bin\n";
            return 2;
        }
        protocols = {ReadProtocolId(argv[2]), ReadProtocolId(argv[3])};
    } else if (argc == 5) {
        const auto operation = ReadOperation(argv[1]);
        if (!operation.target) throw std::runtime_error("expected a projection operation");
        protocols = {static_cast<ProtocolId>(ToWireModel(operation.source)),
                     static_cast<ProtocolId>(ToWireModel(*operation.target))};
    } else {
        std::cerr << "Usage: replay_backend_projection project-to-preview|project-to-2225 C2S|S2C PACKET_ID BODY.bin\n";
        return 2;
    }
    const std::string_view direction(argv[argc - 3]);
    if (direction != "C2S" && direction != "S2C") throw std::runtime_error("expected direction C2S or S2C");

    const std::string_view identifier(argv[argc - 2]);
    PacketId packet = 0;
    const auto end = identifier.data() + identifier.size();
    const auto parsed = std::from_chars(identifier.data(), end, packet);
    if (parsed.ec != std::errc{} || parsed.ptr != end || packet > 1023)
        throw std::runtime_error("expected a numeric packet ID in the 10-bit wire range");

    const AdapterKey key{
        direction == "C2S" ? PacketDirection::ClientToServer : PacketDirection::ServerToClient,
        protocols,
        packet,
    };
    constexpr std::size_t kBodyBudget = 8 * 1024 * 1024;
    const auto source = ReadBody(argv[argc - 1], kBodyBudget, "backend projection");
    std::string output;
    const auto projection = ProjectPacket(key, source, output);
    std::cout << "{\"packet_id\":" << packet << ",\"direction\":\"" << direction
              << "\",\"source_protocol\":" << key.protocols.source << ",\"target_protocol\":" << key.protocols.target
              << ",\"route\":\"" << RouteName(projection.route) << '"';
    if (projection.body) std::cout << ",\"body_status\":\"" << BodyStatusName(projection.body->disposition) << '"';
    if (projection) std::cout << ",\"projected_body_hex\":\"" << Hex(output) << '"';
    std::cout << "}\n";
    return projection ? 0 : 1;
} catch (const std::exception& error) {
    std::cerr << "Backend projection failed: " << error.what() << '\n';
    return 2;
}
