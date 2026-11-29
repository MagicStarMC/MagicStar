#include "ReplayPlayerIngress.h"

#include "MagicStar/PacketAdapters/Preview/PreviewChatAttributes.h"

#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

using namespace magicstar::packet_adapters;
using namespace magicstar::replay;
namespace presentation = magicstar::packet_adapters::preview_presentation;

} // namespace

int main(int argc, char** argv) try {
    if (argc != 4) {
        std::cerr << "Usage: replay_chat_attributes "
                     "inspect-2225|inspect-preview|project-to-preview|project-to-2225 9|345 BODY.bin\n";
        return 2;
    }
    const auto operation = ReadOperation(argv[1]);
    const auto source = ToWireModel(operation.source);
    const std::string_view packet(argv[2]);
    if (packet != "9" && packet != "345") throw std::runtime_error("expected packet ID 9 or 345");
    const auto budget = packet == "9" ? kAvailableCommandsBodyBudget : kAttributeLayerBodyBudget;
    const auto body = ReadBody(argv[3], budget, "Text or attribute layer");
    std::ostringstream fields;
    std::string projected;
    if (packet == "9") {
        presentation::TextSummary summary;
        const auto check = operation.target
            ? presentation::ProjectText(body, source, ToWireModel(*operation.target), projected, summary)
            : presentation::InspectText(body, source, summary);
        if (!check) throw std::runtime_error(check.diagnostic);
        fields << ",\"type\":" << static_cast<unsigned>(summary.type) << ",\"queued\":";
        if (summary.queue_offset) fields << std::boolalpha << summary.queued;
        else fields << "null";
    } else {
        presentation::AttributeLayerSummary summary;
        const auto check = operation.target
            ? presentation::ProjectAttributeLayer(body, source, ToWireModel(*operation.target), projected, summary)
            : presentation::InspectAttributeLayer(body, source, summary);
        if (!check) throw std::runtime_error(check.diagnostic);
        fields << ",\"layer_kind\":" << summary.kind << ",\"string_operands\":" << summary.string_operands;
    }
    std::cout << "{\"packet_id\":" << packet << ",\"wire_model\":\"" << ModelName(operation.source)
              << '"' << fields.str();
    if (operation.target)
        std::cout << ",\"target_wire_model\":\"" << ModelName(*operation.target)
                  << "\",\"projected_body_hex\":\"" << Hex(projected) << '"';
    std::cout << "}\n";
} catch (const std::exception& error) {
    std::cerr << "Text or attribute layer replay failed: " << error.what() << '\n';
    return 1;
}
