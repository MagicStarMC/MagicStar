#include "ReplayPlayerIngress.h"

#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/Preview/PreviewBlockPassenger.h"

namespace {

using namespace magicstar::packet_adapters;
using namespace magicstar::replay;

namespace codec = magicstar::packet_adapters::preview_passenger;

codec::PassengerPacket ReadPacket(std::string_view id) {
    if (id == "12") return codec::PassengerPacket::AddPlayer;
    if (id == "13") return codec::PassengerPacket::AddActor;
    if (id == "357") return codec::PassengerPacket::SetPassengerOfBlock;
    throw std::runtime_error("expected packet ID 12, 13 or 357");
}

}  // namespace

int main(int argc, char** argv) try {
    if (argc != 4) {
        std::cerr << "Usage: replay_passenger_of_block "
                     "inspect-2225|inspect-preview|project-to-preview|project-to-2225 12|13|357 BODY.bin\n";
        return 2;
    }
    const auto operation = ReadOperation(argv[1]);
    const std::string_view id(argv[2]);
    const auto body = ReadBody(argv[3], kP2225ActorDataBodyBudget, "block passenger");
    const auto packet = ReadPacket(id);
    const auto source = ToWireModel(operation.source);
    codec::PassengerLayout layout;
    std::string projected;
    const auto check = operation.target
        ? codec::ProjectBlockPassenger(body, packet, source, ToWireModel(*operation.target), projected, layout)
        : codec::InspectBlockPassenger(body, packet, source, layout);
    if (!check) throw std::runtime_error(check.diagnostic);

    std::cout << "{\"packet_id\":" << id << ",\"wire_model\":\"" << ModelName(operation.source)
              << "\",\"passenger_present\":" << std::boolalpha << layout.pose.has_value()
              << ",\"passenger_offset\":" << layout.offset << ",\"passenger_end\":" << layout.end;
    if (layout.actor_unique_id) std::cout << ",\"actor_unique_id\":" << *layout.actor_unique_id;
    if (layout.pose) std::cout << ",\"pose\":" << static_cast<unsigned>(*layout.pose);
    if (layout.block_type)
        std::cout << ",\"block_type\":" << *layout.block_type
                  << ",\"pack_uuid_wire_hex\":\"" << Hex(std::string_view(layout.pack_uuid.data(), layout.pack_uuid.size())) << '"';
    if (operation.target)
        std::cout << ",\"target_wire_model\":\"" << ModelName(*operation.target)
                  << "\",\"projected_body_hex\":\"" << Hex(projected) << '"';
    std::cout << "}\n";
} catch (const std::exception& error) {
    std::cerr << "Block passenger replay failed: " << error.what() << '\n';
    return 1;
}
