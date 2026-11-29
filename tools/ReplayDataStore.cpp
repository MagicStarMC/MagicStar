#include "ReplayPlayerIngress.h"

#include "MagicStar/PacketAdapters/Preview/PreviewDataStore.h"

#include <cstdint>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>

namespace {

using namespace magicstar::replay;
namespace data_store = magicstar::packet_adapters::preview_data_store;

void WriteUpdate(const data_store::UpdateLayout& layout, std::ostream& fields) {
    if (const auto* update = std::get_if<data_store::PreviewUpdateLayout>(&layout)) {
        fields << ",\"variable_name_bytes\":" << update->variable_name_bytes
               << ",\"scalar_kind\":" << static_cast<std::uint32_t>(update->kind)
               << ",\"update_count\":" << update->count;
        return;
    }
    const auto& fixed = std::get<data_store::FixedUpdateLayout>(layout);
    fields << ",\"store_name_bytes\":" << fixed.store_name_bytes
           << ",\"property_name_bytes\":" << fixed.property_name_bytes
           << ",\"path_bytes\":" << fixed.path_bytes
           << ",\"scalar_kind\":" << static_cast<std::uint32_t>(fixed.kind)
           << ",\"property_update_count\":" << fixed.property_count
           << ",\"path_update_count\":" << fixed.path_count;
}

} // namespace

int main(int argc, char** argv) try {
    if (argc != 4) {
        std::cerr << "Usage: replay_data_store "
                     "inspect-2225|inspect-preview|project-to-preview|project-to-2225 330|332 BODY.bin\n";
        return 2;
    }
    const auto operation = ReadOperation(argv[1]);
    const auto source = ToWireModel(operation.source);
    const std::string_view packet(argv[2]);
    if (packet != "330" && packet != "332") throw std::runtime_error("expected packet ID 330 or 332");
    const auto body = ReadBody(argv[3], data_store::kBodyBudget, "data store");
    std::ostringstream fields;
    std::string projected;
    if (packet == "330") {
        data_store::BatchLayout layout;
        const auto check = operation.target ? data_store::ProjectBatch(body, source, projected, layout)
                                            : data_store::InspectBatch(body, source, layout);
        if (!check) throw std::runtime_error(check.diagnostic);
        fields << ",\"actions\":" << layout.actions << ",\"updates\":" << layout.updates
               << ",\"changes\":" << layout.changes << ",\"removals\":" << layout.removals;
    } else {
        data_store::UpdateLayout layout;
        const auto check = operation.target ? data_store::CheckUpdateProjection(body, source)
                                            : data_store::InspectUpdate(body, source, layout);
        if (!check) throw std::runtime_error(check.diagnostic);
        WriteUpdate(layout, fields);
    }
    std::cout << "{\"packet_id\":" << packet << ",\"wire_model\":\"" << ModelName(operation.source)
              << '"' << fields.str();
    if (operation.target)
        std::cout << ",\"target_wire_model\":\"" << ModelName(*operation.target)
                  << "\",\"projected_body_hex\":\"" << Hex(projected) << '"';
    std::cout << "}\n";
} catch (const std::exception& error) {
    std::cerr << "Data store replay failed: " << error.what() << '\n';
    return 1;
}
