#include "MagicStar/PacketAdapters/Preview/PreviewStartup.h"

#include <cstddef>
#include <fstream>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

using magicstar::packet_adapters::kStartGameBodyBudget;
using namespace magicstar::packet_adapters::preview_startup;

enum class Operation { Inspect2225, InspectPreview, ProjectPreview };

Operation ReadOperation(std::string_view argument) {
    if (argument == "inspect-2225") return Operation::Inspect2225;
    if (argument == "inspect-preview") return Operation::InspectPreview;
    if (argument == "project-preview") return Operation::ProjectPreview;
    throw std::runtime_error("unknown operation");
}

std::string ReadBody(const char* path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("could not open StartGame body");
    std::string body(kStartGameBodyBudget + 1, '\0');
    input.read(body.data(), static_cast<std::streamsize>(body.size()));
    if (input.bad() || (input.fail() && !input.eof()))
        throw std::runtime_error("could not read StartGame body");
    body.resize(static_cast<std::size_t>(input.gcount()));
    if (body.size() > kStartGameBodyBudget)
        throw std::runtime_error("StartGame body exceeds the replay budget");
    return body;
}

StartGameJoinLayout ReadJoinLayout(std::string_view body, WireModel model) {
    StartGameJoinLayout layout;
    switch (InspectStartGame(body, model, layout)) {
    case StartGameReadStatus::Read: return layout;
    case StartGameReadStatus::CapacityExceeded:
        throw std::runtime_error("StartGame body exceeds the replay budget");
    case StartGameReadStatus::InvalidSharedFields:
        throw std::runtime_error("invalid shared StartGame fields");
    case StartGameReadStatus::InvalidManagedChat:
        throw std::runtime_error("invalid assumed managedChat field");
    case StartGameReadStatus::InvalidTelemetry:
        throw std::runtime_error("invalid StartGame telemetry, chat restriction, or body end");
    }
    throw std::runtime_error("unknown StartGame read status");
}

std::string ProjectTo2225(std::string_view body) {
    std::string projected;
    const auto status = ProjectStartGame(body, WireModel::P2259, WireModel::P2225, projected);
    if (status == ProjectionStatus::CannotRepresent)
        throw std::runtime_error("enabled Managed Chat cannot be represented by StartGame 2225");
    if (status != ProjectionStatus::Converted)
        throw std::runtime_error("projected body failed complete 2225 decoding");
    return projected;
}

std::string ProjectTo2225World(std::string_view body, std::string_view reference) {
    std::string projected;
    using Status = StartGameWorldProjectionStatus;
    switch (ProjectPreviewStartGameTo2225World(body, reference, projected)) {
    case Status::Converted: return projected;
    case Status::InvalidPreviewBody: throw std::runtime_error("invalid preview StartGame body");
    case Status::Invalid2225Reference: throw std::runtime_error("invalid reference 2225 StartGame body");
    case Status::ManagedChatEnabled:
        throw std::runtime_error("enabled Managed Chat cannot be represented by StartGame 2225");
    case Status::IncompatibleBlockIdMode:
        throw std::runtime_error("the preview and reference use different block ID modes");
    case Status::CapacityExceeded: throw std::runtime_error("StartGame exceeds the replay budget");
    }
    throw std::runtime_error("unknown StartGame world projection status");
}

std::string Hex(std::string_view bytes) {
    constexpr std::string_view digits = "0123456789abcdef";
    std::string encoded;
    encoded.reserve(bytes.size() * 2);
    for (const unsigned char byte : bytes) {
        encoded.push_back(digits[byte >> 4]);
        encoded.push_back(digits[byte & 15]);
    }
    return encoded;
}

}  // namespace

int main(int argc, char** argv) try {
    const bool project_world = argc >= 2 && std::string_view(argv[1]) == "project-preview-to-2225-world";
    if (argc != (project_world ? 4 : 3)) {
        std::cerr << "Usage: replay_start_game_managed_chat "
                     "inspect-2225|inspect-preview|project-preview BODY.bin\n"
                     "       replay_start_game_managed_chat project-preview-to-2225-world "
                     "PREVIEW_BODY.bin TARGET_WORLD_2225_BODY.bin\n";
        return 2;
    }
    if (project_world) {
        const auto preview = ReadBody(argv[2]);
        const auto reference = ReadBody(argv[3]);
        const auto projected = ProjectTo2225World(preview, reference);
        std::cout << "{\"wire_model\":\"2259-preview-assumption\",\"target_wire_model\":\"2225\","
                     "\"target_world_source\":\"caller-supplied-2225-reference\",\"packet_id\":11,"
                     "\"projected_body_hex\":\"" << Hex(projected) << "\"}\n";
        return 0;
    }
    const auto operation = ReadOperation(argv[1]);
    const auto body = ReadBody(argv[2]);
    const auto wire = operation == Operation::Inspect2225 ? WireModel::P2225 : WireModel::P2259;
    const auto layout = ReadJoinLayout(body, wire);
    std::optional<std::string> projected_hex;
    if (operation == Operation::ProjectPreview) projected_hex = Hex(ProjectTo2225(body));
    const auto* model = operation == Operation::Inspect2225 ? "2225" : "2259-preview-assumption";
    const auto* managed_chat = !layout.managed_chat ? "null" : (*layout.managed_chat ? "true" : "false");
    std::cout << "{\"wire_model\":\"" << model << "\",\"packet_id\":11,\"join_present\":"
              << std::boolalpha << layout.has_join << ",\"common_end\":" << layout.common_end
              << ",\"telemetry_offset\":" << layout.telemetry_offset << ",\"managed_chat\":" << managed_chat;
    if (projected_hex) std::cout << ",\"projected_body_hex\":\"" << *projected_hex << '"';
    std::cout << "}\n";
} catch (const std::exception& error) {
    std::cerr << "StartGame replay failed: " << error.what() << '\n';
    return 1;
}
