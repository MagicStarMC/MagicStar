#include "ReplayPlayerIngress.h"

#include "MagicStar/PacketAdapters/Preview/PreviewCommandEditors.h"

#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

using namespace magicstar::packet_adapters;
using namespace magicstar::replay;
namespace commands = magicstar::packet_adapters::preview_command;

} // namespace

int main(int argc, char** argv) try {
    if (argc != 4) {
        std::cerr << "Usage: replay_command_editors "
                     "inspect-2225|inspect-preview|project-to-preview|project-to-2225 77|78|79|90 BODY.bin\n";
        return 2;
    }
    const auto operation = ReadOperation(argv[1]);
    const auto source = ToWireModel(operation.source);
    const std::string_view packet(argv[2]);
    const auto budget = packet == "79" ? kAvailableCommandsBodyBudget : commands::kRequestBodyBudget;
    const auto body = ReadBody(argv[3], budget, "command or editor");
    std::ostringstream fields;
    std::string projected;
    if (packet == "77") {
        commands::VersionPolicy policy;
        const auto check = operation.target ? commands::ProjectRequest(body, projected, policy)
                                            : commands::InspectRequest(body, policy);
        if (!check) throw std::runtime_error(check.diagnostic);
        const auto* name = policy == commands::VersionPolicy::ExplicitCommon ? "explicit-common" :
                           policy == commands::VersionPolicy::ReceiverSelected ? "receiver-selected" : "unverified";
        fields << ",\"version_policy\":\"" << name << '"';
    } else if (packet == "78" || packet == "90") {
        const auto editor = packet == "78" ? commands::EditorPacket::CommandBlockUpdate
                                            : commands::EditorPacket::StructureBlockUpdate;
        commands::EditorLayout layout;
        const auto check = operation.target
            ? commands::ProjectEditor(body, editor, source, ToWireModel(*operation.target), projected, layout)
            : commands::InspectEditor(body, editor, source, layout);
        if (!check) throw std::runtime_error(check.diagnostic);
        if (operation.source == WireModel::Preview2259) {
            const auto* flag = packet == "78" ? "last_output_is_raw_message" : "keep_structure_void";
            fields << ",\"" << flag << "\":" << std::boolalpha << layout.preview_flag;
        }
    } else if (packet == "79") {
        commands::OutputLayout layout;
        const auto check = operation.target
            ? commands::ProjectOutput(body, source, ToWireModel(*operation.target), projected, layout)
            : commands::InspectOutput(body, source, layout);
        if (!check) throw std::runtime_error(check.diagnostic);
        fields << ",\"message_count\":" << layout.message_count << ",\"raw_message_count\":" << layout.raw_message_count;
    } else {
        throw std::runtime_error("expected packet ID 77, 78, 79 or 90");
    }
    std::cout << "{\"packet_id\":" << packet << ",\"wire_model\":\"" << ModelName(operation.source)
              << '"' << fields.str();
    if (operation.target)
        std::cout << ",\"target_wire_model\":\"" << ModelName(*operation.target)
                  << "\",\"projected_body_hex\":\"" << Hex(projected) << '"';
    std::cout << "}\n";
} catch (const std::exception& error) {
    std::cerr << "Command editor replay failed: " << error.what() << '\n';
    return 1;
}
