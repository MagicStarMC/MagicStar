#include "ReplayPlayerIngress.h"

#include "MagicStar/PacketAdapters/Preview/PreviewInventoryPublication.h"

#include <cstddef>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

using namespace magicstar::packet_adapters;
using namespace magicstar::replay;

namespace codec = magicstar::packet_adapters::preview_inventory;

codec::PublicationPacket ReadPacket(std::string_view packet) {
    if (packet == "49") return codec::PublicationPacket::InventoryContent;
    if (packet == "50") return codec::PublicationPacket::InventorySlot;
    if (packet == "148") return codec::PublicationPacket::StackResponse;
    if (packet == "317") return codec::PublicationPacket::ContainerCleanup;
    throw std::runtime_error("packet ID must be 49, 50, 148 or 317");
}

void WriteNames(const codec::PublicationSummary& summary) {
    const char* separator = "";
    for (std::size_t name = 0; name < summary.names.size(); ++name) {
        if (!summary.names[name]) continue;
        std::cout << separator << name;
        separator = ",";
    }
}

}  // namespace

int main(int argc, char** argv) try {
    if (argc != 4) {
        std::cerr << "Usage: replay_inventory_publication "
                     "inspect-2225|inspect-preview|project-to-preview|project-to-2225 49|50|148|317 BODY.bin\n";
        return 2;
    }
    const auto operation = ReadOperation(argv[1]);
    const auto packet = ReadPacket(argv[2]);
    const auto body = ReadBody(argv[3], kP2225InventoryBodyBudget, "inventory publication");
    const auto source = ToWireModel(operation.source);
    codec::PublicationSummary containers;
    std::string projected;
    const auto check = operation.target
        ? codec::ProjectPublication(body, packet, source, ToWireModel(*operation.target), projected, containers)
        : codec::InspectPublication(body, packet, source, containers);
    if (!check) throw std::runtime_error(check.diagnostic);

    std::cout << "{\"packet_id\":" << static_cast<unsigned>(packet) << ",\"wire_model\":\"" << ModelName(operation.source)
              << "\",\"body_bytes\":" << body.size() << ",\"container_count\":" << containers.container_count
              << ",\"dynamic_id_count\":" << containers.dynamic_id_count
              << ",\"zero_dynamic_id_count\":" << containers.zero_dynamic_id_count
              << ",\"container_names\":[";
    WriteNames(containers);
    std::cout << ']';
    if (operation.target) {
        std::cout << ",\"target_wire_model\":\"" << ModelName(*operation.target)
                  << "\",\"projected_body_hex\":\"" << Hex(projected) << '"';
    }
    std::cout << "}\n";
} catch (const std::exception& error) {
    std::cerr << "Inventory publication replay failed: " << error.what() << '\n';
    return 1;
}
