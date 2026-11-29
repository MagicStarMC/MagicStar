#include "ReplayPlayerIngress.h"

#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/Preview/PreviewConnectionControls.h"

namespace {

using namespace magicstar::packet_adapters;
using namespace magicstar::replay;

namespace codec = magicstar::packet_adapters::preview_control;

void ReplayDisconnect(std::string_view body, const ReplayOperation& operation, std::string& projected) {
    P2225DisconnectBody parsed;
    const auto source = ToWireModel(operation.source);
    const auto check = operation.target
        ? codec::ProjectDisconnect(body, source, ToWireModel(*operation.target), projected, parsed)
        : codec::InspectDisconnect(body, source, parsed);
    if (!check) throw std::runtime_error(check.diagnostic);

    std::cout << "{\"packet_id\":5,\"wire_model\":\"" << ModelName(operation.source)
              << "\",\"reason\":" << parsed.reason << ",\"has_messages\":"
              << (parsed.has_messages ? "true" : "false");
}

void ReplayPlayerAction(std::string_view body, const ReplayOperation& operation, std::string& projected) {
    P2225PlayerActionBody parsed;
    const auto check = operation.target
        ? codec::ProjectPlayerAction(body, ToWireModel(operation.source), ToWireModel(*operation.target), projected, parsed)
        : codec::InspectPlayerAction(body, parsed);
    if (!check) throw std::runtime_error(check.diagnostic);

    const auto* changed_action = operation.source == WireModel::P2225 ? "\"InternalUpdate\"" : "\"SwapOffhand\"";
    std::cout << "{\"packet_id\":36,\"wire_model\":\"" << ModelName(operation.source)
              << "\",\"runtime_id\":" << parsed.runtime_id << ",\"action\":" << parsed.action
              << ",\"action_38\":" << (parsed.action == codec::kChangedPlayerAction ? changed_action : "null");
}

}  // namespace

int main(int argc, char** argv) try {
    if (argc != 4) {
        std::cerr << "Usage: replay_connection_controls "
                     "inspect-2225|inspect-preview|project-to-preview|project-to-2225 5|36 BODY.bin\n";
        return 2;
    }
    const auto operation = ReadOperation(argv[1]);
    const std::string_view packet_id(argv[2]);
    const auto body = ReadBody(argv[3], codec::kBodyBudget, "connection control");
    std::string projected;
    if (packet_id == "5") {
        ReplayDisconnect(body, operation, projected);
    } else if (packet_id == "36") {
        ReplayPlayerAction(body, operation, projected);
    } else {
        throw std::runtime_error("expected packet ID 5 or 36");
    }
    if (operation.target)
        std::cout << ",\"target_wire_model\":\"" << ModelName(*operation.target)
                  << "\",\"projected_body_hex\":\"" << Hex(projected) << '"';
    std::cout << "}\n";
} catch (const std::exception& error) {
    std::cerr << "Connection control replay failed: " << error.what() << '\n';
    return 1;
}
