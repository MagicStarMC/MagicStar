#include "ReplayPlayerIngress.h"

#include "MagicStar/PacketAdapters/Preview/PreviewPlayerMovement.h"

#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

using namespace magicstar::packet_adapters;
using namespace magicstar::replay;

namespace codec = magicstar::packet_adapters::preview_ingress;

}  // namespace

int main(int argc, char** argv) try {
    if (argc != 3) {
        std::cerr << "Usage: replay_player_movement "
                     "inspect-2225|inspect-preview|project-to-preview|project-to-2225 BODY.bin\n";
        return 2;
    }
    const auto operation = ReadOperation(argv[1]);
    const auto body = ReadBody(argv[2], kPlayerAuthInputFrameBudget, "PlayerAuthInput");
    const auto source = ToWireModel(operation.source);
    P2225OrdinaryPlayerAuthInputLayout layout;
    std::string projected;
    const auto check = operation.target
        ? codec::ProjectOrdinaryMovement(body, source, ToWireModel(*operation.target), projected, layout)
        : codec::InspectOrdinaryMovement(body, source, layout);
    if (!check) throw std::runtime_error(check.diagnostic);

    const auto* changed_flag_name =
        operation.source == WireModel::P2225 ? "\"InternalUpdate\"" : "\"SwapOffhand\"";
    std::cout << "{\"packet_id\":144,\"wire_model\":\"" << ModelName(operation.source)
              << "\",\"body_bytes\":" << body.size() << ",\"flags_count\":" << layout.flagsCount
              << ",\"input_mode\":" << layout.inputMode << ",\"play_mode\":" << layout.playMode
              << ",\"interaction_model\":" << layout.interactionModel
              << ",\"flag_65\":" << (layout.flags[codec::kChangedInputFlag] ? changed_flag_name : "null");
    if (operation.target) {
        std::cout << ",\"target_wire_model\":\"" << ModelName(*operation.target)
                  << "\",\"projected_body_hex\":\"" << Hex(projected) << '"';
    }
    std::cout << "}\n";
} catch (const std::exception& error) {
    std::cerr << "PlayerAuthInput replay failed: " << error.what() << '\n';
    return 1;
}
