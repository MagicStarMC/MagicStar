#include "MagicStar/PacketAdapters/P121/P121Gameplay.h"
#include "MagicStar/PacketAdapters/P121/P121InitialLoading.h"
#include "MagicStar/PacketAdapters/P1001/P1001Ingress.h"
#include "MagicStar/PacketAdapters/P944/P944ChunkDelivery.h"
#include "MagicStar/PacketAdapters/Common/StartGameSnapshot.h"

#include <fstream>
#include <iostream>
#include <iterator>

using namespace magicstar::packet_adapters;

int main() {
    detail::StartGameWriter native;
    native.varSigned32(2);
    native.varSigned32(-1);
    native.varSigned32(3);
    for (int y : {-4, 64}) {
        native.varUInt32(1);
        native.varSigned32(1);
        native.varSigned32(y);
        native.varSigned32(2);
        native.varUInt32(0xdbf44120U);
        native.varUInt32(y < 0 ? 3 : 2);
        native.varUInt64(y < 0 ? 0x100000001ULL : 0);
        native.varUInt32(y < 0 ? 1 : 0);
    }
    for (int protocol : kP121SupportedProtocols) {
        std::ifstream blocks(std::to_string(protocol) + ".blocks", std::ios::binary);
        const std::string expected(std::istreambuf_iterator<char>{blocks}, {});
        std::string target;
        if (expected.empty() || ConvertP2225BlockUpdateToP121(protocol, 172, native.bytes, target) !=
                P2225ChunkConversionStatus::Converted || target != expected) {
            std::cerr << "bulk block update mismatch for protocol " << protocol << '\n';
            return 1;
        }
        const bool legacy = P121NeedsInitialLoadingEnd(protocol);
        const std::array ids{69U, 113U, legacy ? 45U : 312U};
        for (std::size_t i = 0; i < ids.size(); ++i) {
            const auto name = std::to_string(protocol) + ".spawn." + std::to_string(i);
            std::ifstream input(name, std::ios::binary);
            const std::string frame(std::istreambuf_iterator<char>{input}, {});
            std::size_t offset = 0;
            const auto id = ids[i];
            if (wire::readVarUInt<std::uint32_t>(frame, offset) != id) {
                std::cerr << name << ": missing or incorrect packet header\n";
                return 1;
            }
            const auto route = ClassifyP121ClientPacket(protocol, id);
            const auto body = std::string_view(frame).substr(offset);
            BootstrapControlFrame control;
            if (id == 69) {
                if (body == std::string_view("\x20\x10", 2) && route == P975ClientRoute::Bootstrap &&
                    InspectP975BootstrapControlFrame(frame, control) == BootstrapControlStatus::kValidated) continue;
            } else if (route == P975ClientRoute::AnnouncedPlayer &&
                       ValidateAnnouncedPlayerRequest(id, body, 130) &&
                       !ValidateAnnouncedPlayerRequest(id, body, 0) &&
                       (id == 312 ? frame == kP2225InitialLoadingEndFrame :
                                    !ValidateAnnouncedPlayerRequest(id, body, 131))) {
                continue;
            }
            std::cerr << name << ": ingress check failed for packet " << id << '\n';
            return 1;
        }
    }
    std::cout << "Spawn ingress and two-layer block updates passed for "
              << kP121SupportedProtocols.size() << " protocols\n";
}
