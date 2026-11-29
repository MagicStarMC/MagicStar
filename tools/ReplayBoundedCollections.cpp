#include "ReplayPlayerIngress.h"

#include "MagicStar/PacketAdapters/Preview/PreviewBoundedCollections.h"

#include <cstdint>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

using namespace magicstar::packet_adapters;
using namespace magicstar::replay;
namespace collections = magicstar::packet_adapters::preview_collections;

} // namespace

int main(int argc, char** argv) try {
    if (argc != 4) {
        std::cerr << "Usage: replay_bounded_collections "
                     "inspect-2225|inspect-preview|project-to-preview|project-to-2225 152|160|315 BODY.bin\n";
        return 2;
    }
    const auto operation = ReadOperation(argv[1]);
    const auto source = ToWireModel(operation.source);
    const std::string_view packet(argv[2]);
    const auto body = ReadBody(argv[3], collections::kBodyBudget, "bounded collection");
    std::ostringstream fields;
    std::string projected;
    if (packet == "152") {
        P2225EmoteList layout;
        const auto check = operation.target
            ? collections::ProjectEmotes(body, source, ToWireModel(*operation.target), projected, layout)
            : collections::InspectEmotes(body, source, layout);
        if (!check) throw std::runtime_error(check.diagnostic);
        fields << ",\"runtime_id\":" << layout.runtime_id << ",\"emote_count\":" << layout.emote_count;
    } else if (packet == "160") {
        std::uint32_t count;
        const auto check = operation.target
            ? collections::ProjectFog(body, source, ToWireModel(*operation.target), projected, count)
            : collections::InspectFog(body, source, count);
        if (!check) throw std::runtime_error(check.diagnostic);
        fields << ",\"fog_count\":" << count;
    } else if (packet == "315") {
        P2225DiagnosticsCounts layout;
        const auto check = operation.target
            ? collections::ProjectDiagnostics(body, source, ToWireModel(*operation.target), projected, layout)
            : collections::InspectDiagnostics(body, source, layout);
        if (!check) throw std::runtime_error(check.diagnostic);
        fields << ",\"memory_category_count\":" << layout.memory_categories
               << ",\"whisker_scope_count\":" << layout.whisker_scopes;
    } else {
        throw std::runtime_error("expected packet ID 152, 160 or 315");
    }
    std::cout << "{\"packet_id\":" << packet << ",\"wire_model\":\"" << ModelName(operation.source)
              << '"' << fields.str();
    if (operation.target)
        std::cout << ",\"target_wire_model\":\"" << ModelName(*operation.target)
                  << "\",\"projected_body_hex\":\"" << Hex(projected) << '"';
    std::cout << "}\n";
} catch (const std::exception& error) {
    std::cerr << "Collection replay failed: " << error.what() << '\n';
    return 1;
}
