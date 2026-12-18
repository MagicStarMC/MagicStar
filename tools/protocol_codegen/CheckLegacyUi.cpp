#include "MagicStar/PacketAdapters/Common/LegacyDataDrivenUi.h"
#include "MagicStar/PacketAdapters/Common/LegacyDataStore.h"
#include "MagicStar/PacketAdapters/P1001/P1001Ingress.h"
#include "MagicStar/PacketAdapters/P975/P975PacketRoutes.h"

#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>

using namespace magicstar::packet_adapters;

namespace {
std::string readBody(const std::string& name) {
    std::ifstream file(name, std::ios::binary);
    if (!file) throw std::runtime_error("missing " + name);
    return {std::istreambuf_iterator<char>(file), {}};
}

enum class Disposition { Deliver, Reject };

void checkPacket(int protocol, unsigned id, const std::string& sample, Disposition expected = Disposition::Deliver) {
    const auto legacy = std::to_string(protocol);
    const bool inbound = id == 343 || id == 332;
    const auto source = inbound ? legacy : "2225";
    const auto destination = inbound ? "2225" : legacy;
    const auto name = source + "-to-" + destination + "." + sample;
    const auto body = readBody(source + "." + sample);
    std::string projected;
    const auto convert = [&](std::string_view input) {
        switch (id) {
        case 330:
            if (!ValidateLegacyDataStoreBatch(protocol, input)) return false;
            projected.assign(input);
            return true;
        case 332:
            if (!ValidateLegacyDataStoreUpdate(protocol, input)) return false;
            projected.assign(input);
            return true;
        case 343: return ConvertP1001RequestBody(id, input, projected);
        default: return ProjectLegacyDataDrivenScreen(protocol, id, input, projected);
        }
    };
    if (convert(body) != (expected == Disposition::Deliver))
        throw std::runtime_error("unexpected disposition: " + name);
    if (expected == Disposition::Reject) return;
    std::ofstream file(name, std::ios::binary);
    if (!(file << projected)) throw std::runtime_error("write failed: " + name);
    if (convert(body + '\0') || (!body.empty() && convert(body.substr(0, body.size() - 1))))
        throw std::runtime_error("accepted trailing or truncated bytes: " + name);
    if (id == 343 && convert(body.substr(0, body.size() - 1) + '\x05'))
        throw std::runtime_error("accepted unknown close reason: " + name);
}

void checkCloudburstRequests(int protocol) {
    const auto prefix = "cloudburst-" + std::to_string(protocol);
    for (int control = 0; control < 3; ++control) {
        const auto name = prefix + ".update-" + std::to_string(control);
        if (!ValidateLegacyDataStoreUpdate(protocol, readBody(name)))
            throw std::runtime_error("rejected Cloudburst update: " + name);
    }
    if (protocol == 924) return;
    for (int reason = 0; reason < 5; ++reason) {
        const auto name = prefix + ".reason-" + std::to_string(reason);
        const auto body = readBody(name);
        std::string projected;
        if (!ConvertP1001RequestBody(343, body, projected) || projected != body)
            throw std::runtime_error("changed or rejected Cloudburst screen reply: " + name);
    }
}
} // namespace

int main(int argc, char** argv) try {
    if (argc == 2 && std::string_view(argv[1]) == "--cloudburst") {
        for (int p : {924, 944, 975, 1001}) checkCloudburstRequests(p);
        std::cout << "C++ accepted 12 Cloudburst updates and preserved 15 named screen replies\n";
        return 0;
    }
    if (argc != 1) throw std::runtime_error("usage: CheckLegacyUi [--cloudburst]");
    for (int p : {924, 944, 975, 1001}) {
        const auto forms = p == 924 ? Disposition::Reject : Disposition::Deliver;
        checkPacket(p, 333, "show");
        checkPacket(p, 333, "bound", forms);
        checkPacket(p, 334, "close-all");
        checkPacket(p, 334, "close", forms);
        checkPacket(p, 335, "reload");
        checkPacket(p, 336, "texture");
        checkPacket(p, 330, "store");
        if (p != 1001) {
            using Route = P975ClientRoute;
            if (ClassifyP975ClientPacket(p, 332) != Route::SpawnedWorld ||
                ClassifyP975ClientPacket(p, 343) != (p == 924 ? Route::Discard : Route::SpawnedWorld) ||
                ClassifyP975ClientPacket(p, 332 | 0x400) != Route::Discard ||
                ClassifyP975ClientPacket(p, 343 | 0x400) != Route::Discard)
                throw std::runtime_error("incorrect request route");
        }
        if (p == 924) continue;
        for (int reason = 0; reason < 5; ++reason)
            checkPacket(p, 343, "reason-" + std::to_string(reason));
        checkPacket(p, 343, "no-form", Disposition::Reject);
        for (int control = 0; control < 3; ++control)
            checkPacket(p, 332, "update-" + std::to_string(control),
                        p == 1001 ? Disposition::Deliver : Disposition::Reject);
    }
    std::cout << "Rejected incompatible 944/975 Go LE32 control tags, unsupported 924 forms, missing form IDs, unknown reasons, "
                 "trailing bytes and truncated bodies\n";
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
