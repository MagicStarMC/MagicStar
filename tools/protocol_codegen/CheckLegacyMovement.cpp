#define NOMINMAX
#include "MagicStar/Native/PacketBodyDigest.h"
#include "MagicStar/PacketAdapters/P944/P944Input.h"
#include "MagicStar/PacketAdapters/P2168/P2168ItemRegistry.h"
#include "MagicStar/PacketAdapters/P2168/P2168PlayerAuthInput.h"
#include "MagicStar/PacketAdapters/P2193/P2193WorldEgress.h"
#include "MagicStar/PacketAdapters/P2259/P2259Routes.h"
#include "MagicStar/PacketAdapters/P2225/P2225ItemRegistry.h"
#include "MagicStar/PacketAdapters/P2225/P2225PlayerMovement.h"
#include "MagicStar/PacketAdapters/P975/P975World.h"
#include "MagicStar/PacketAdapters/P975/P975ItemRegistry.h"

#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <vector>

using namespace magicstar::packet_adapters;

namespace {
static_assert(p2259::SharedServerPacket(19) && p2259::SharedServerPacket(111));
static_assert(DescribeP2193WorldPacket(19).payload == P2193WorldPayload::NativeBody &&
              DescribeP2193WorldPacket(111).payload == P2193WorldPayload::NativeBody);

std::string readDelta(std::ifstream& stream) {
    const int size = stream.get();
    if (size <= 0) throw std::runtime_error("missing actor delta");
    std::string body(size, '\0');
    if (!stream.read(body.data(), size)) throw std::runtime_error("truncated actor delta");
    return body;
}

void checkDeltas(int protocol) {
    std::ifstream source("2225.deltas", std::ios::binary);
    std::ifstream expected(std::to_string(protocol) + ".deltas", std::ios::binary);
    const auto convert = protocol == 2168 ? ConvertP2225MoveActorDeltaToP2168 :
                         protocol == 975 ? ConvertP2225MoveActorDeltaToP975 : convertP2225MoveActorDeltaToP1001;
    for (int mask = 0; mask < 1024; ++mask) {
        const auto body = readDelta(source);
        std::string output;
        if (protocol >= 2193) output = body;
        else if (convert(body, output) != PlayerMovementConversionStatus::Converted)
            throw std::runtime_error("actor delta rejected " + std::to_string(mask));
        if (output != readDelta(expected))
            throw std::runtime_error(std::to_string(protocol) + " actor delta mask " + std::to_string(mask));
    }
}

std::string load(int codec, int target, std::string_view kind, int scenario) {
    const auto path = std::to_string(codec) + "." + std::to_string(target) + "." +
                      std::string(kind) + "." + std::to_string(scenario);
    std::ifstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error(path);
    return {std::istreambuf_iterator<char>(file), {}};
}

constexpr std::int16_t nativeShield = 358;

std::optional<ItemIdentity> resolveShield(std::int16_t id, std::uint32_t meta) {
    if (id != nativeShield || meta != 0) return std::nullopt;
    return ItemIdentity{"minecraft:shield", 0};
}

struct ShieldBinding {
    std::int16_t id;
    std::shared_ptr<const P2168ItemBinding> p2168{};
    std::shared_ptr<const P2193ItemBinding> p2193{};
    P975PlayerAuthInputResolvers legacy{};
};

ShieldBinding bindShield(int protocol) {
    std::ifstream file("registry.bin", std::ios::binary);
    const std::string registry{std::istreambuf_iterator<char>(file), {}};
    if (protocol == 2168) {
        P2168PreparedItemRegistry p;
        if (PrepareP2168ItemRegistry(registry, magicstar::native::Sha256Lowercase, p) !=
            P2168ItemRegistryStatus::Converted)
            throw std::runtime_error("2168 item binding rejected registry of " + std::to_string(registry.size()) + " bytes");
        if (p.binding->FindName(nativeShield) != "minecraft:shield")
            throw std::runtime_error("2168 shield identity");
        return {nativeShield, p.binding};
    }
    if (protocol == 2193) {
        P2193PreparedItemRegistry p;
        if (PrepareP2193ItemRegistry(registry, magicstar::native::Sha256Lowercase, p) !=
            ItemRegistryStatus::Converted) throw std::runtime_error("2193 item binding");
        const auto id = p.binding->ToTargetItemId(nativeShield).value();
        if (p.binding->ToSourceItemId(id) != nativeShield || !p.binding->ContainsName("minecraft:shield"))
            throw std::runtime_error("2193 shield identity");
        return {id, {}, p.binding};
    }
    if (protocol == 1001 || protocol == 2225 || protocol == 2259) {
        static_assert(p2259::SharedServerPacket(162)); // 2259 uses the backend's ItemRegistry.
        std::vector<detail::P2225ItemRegistryEntryView> entries;
        if (detail::ReadP2225ItemRegistry(registry, entries) != ItemRegistryStatus::Converted)
            throw std::runtime_error("native registry");
        for (const auto& entry : entries)
            if (entry.name == "minecraft:shield" && entry.item_id == nativeShield) return {entry.item_id};
        throw std::runtime_error("native shield identity");
    }
    if (protocol == 975) {
        P975PreparedItemRegistry p;
        if (PrepareP975ItemRegistry(registry, magicstar::native::Sha256Lowercase, p) !=
            P975ItemRegistryStatus::Converted) throw std::runtime_error("975 registry");
        const auto id = p.binding->TargetId(nativeShield).value();
        if (p.binding->SourceId(id) != nativeShield || p.binding->FindTargetName(id) != "minecraft:shield")
            throw std::runtime_error("975 shield identity");
        return {id};
    }
    P944PreparedItemRegistry p;
    const auto layout = protocol == 944 ? Legacy924Or944::P944 : Legacy924Or944::P924;
    if (PrepareP944ItemRegistry(registry, magicstar::native::Sha256Lowercase, p, layout, protocol) !=
        P944RegistryStatus::Converted) throw std::runtime_error("legacy registry");
    const auto id = p.binding->TargetId(nativeShield).value();
    const auto* fact = p.binding->FindIncoming(id);
    if (!fact || fact->source_id != nativeShield || fact->name != "minecraft:shield")
        throw std::runtime_error("legacy shield identity");
    return {id};
}

bool projectTransaction(int protocol, std::string_view body, std::string& output, const ShieldBinding& shield) {
    const auto& legacy = shield.legacy.transaction;
    switch (protocol) {
    case 2259:
        return p2259::ProjectRequest(30, body, output) == p2259::Ingress::Projected;
    case 2193:
        return ConvertP2193TransactionToP2225(body, output, {*shield.p2193, resolveShield, {}}) ==
               P2193InventoryStatus::Converted;
    case 2168:
        return ConvertP2168InventoryTransactionBodyToP2225(
            body, output, {{shield.p2168.get(), resolveShield, nullptr}, {}}) == P2168TransactionStatus::Converted;
    case 1001:
        return convertP1001InventoryTransactionBodyToP2225(body, output, {resolveShield, {}}) ==
               P2225InventoryConversionStatus::Converted;
    case 975:
        return ConvertP975InventoryTransactionBodyToP2225(body, output, legacy) == P975InventoryStatus::Converted;
    case 944:
        return ConvertP944TransactionBodyToP2225(body, output, legacy) == P975InventoryStatus::Converted;
    case 924:
        return ConvertP944TransactionBodyToP2225<Legacy924Or944::P924>(body, output, legacy) ==
               P975InventoryStatus::Converted;
    default:
        return ConvertP121TransactionBodyToP2225(protocol, body, output, legacy, SelectLegacyBlockProjector(protocol)) ==
               P975InventoryStatus::Converted;
    }
}

PlayerAuthInputConversionStatus project(int protocol, std::string_view frame, std::string& output,
                                        const ShieldBinding& shield) {
    using Status = PlayerAuthInputConversionStatus;
    const auto& items = shield.legacy;
    switch (protocol) {
    case 2259:
        if (p2259::ProjectRequest(144, frame.substr(2), output) != p2259::Ingress::Projected)
            return Status::Unsupported;
        output.insert(0, frame.substr(0, 2));
        return Status::Converted;
    case 2193:
        if (ConvertP2193GameplayInputToP2225(frame.substr(2), output, {*shield.p2193, resolveShield, {}}) !=
            P2193InventoryStatus::Converted) return Status::Unsupported;
        output.insert(0, frame.substr(0, 2));
        return Status::Converted;
    case 2168: {
        const P2168ItemAccess access{shield.p2168.get(), resolveShield, nullptr};
        return ConvertP2168PlayerAuthInputFrameToP2225(frame, output, {{access, {}}, access}) ==
            P2168PlayerAuthInputStatus::Converted ? Status::Converted : Status::Unsupported;
    }
    case 1001: return convertP1001PlayerAuthInputToP2225(frame, output, {resolveShield, {}});
    case 975: return ConvertP975PlayerAuthInputFrameToP2225(frame, output, items);
    case 944: return ConvertP944PlayerAuthInputFrameToP2225(frame, output, items);
    case 924: return ConvertP944PlayerAuthInputFrameToP2225<Legacy924Or944::P924>(frame, output, items);
    default: return ConvertP121PlayerAuthInputFrameToP2225(protocol, frame, output, items,
                                                         SelectLegacyBlockProjector(protocol));
    }
}
}

int main(int argc, char** argv) try {
    if (argc < 2) return 2;
    if (argc == 3 && std::string_view(argv[1]) == "--shield-id") {
        std::cout << bindShield(std::stoi(argv[2])).id << '\n';
        return 0;
    }
    for (int i = 1; i < argc; ++i) {
        const int protocol = std::stoi(argv[i]);
        auto items = bindShield(protocol);
        if (protocol <= 975) {
            items.legacy.transaction.item.native_item = [shield = items.id](
                std::int16_t id, std::uint32_t meta) -> std::optional<P975NativeItem> {
                if (id != shield || meta != 0) return std::nullopt;
                return P975NativeItem{nativeShield, 0};
            };
        }
        int cases = 0;
        for (int scenario = 0; scenario <= 10; ++scenario) {
            ++cases;
            std::string output;
            auto input = "\x90\x01" + load(protocol, protocol, "input", scenario);
            const auto status = project(protocol, input, output, items);
            if (status != PlayerAuthInputConversionStatus::Converted ||
                output != "\x90\x01" + load(2225, protocol, "input", scenario)) {
                std::cerr << protocol << " PlayerAuthInput scenario " << scenario << " status " << int(status) << '\n';
                return 1;
            }
            if (scenario >= 4) continue;
            const auto move = protocol == 2168 ? ConvertP2225MovePlayerToP2168 :
                              protocol == 975 ? ConvertP2225MovePlayerToP975 : convertP2225MovePlayerToP1001;
            const auto body = load(2225, protocol, "move", scenario);
            if (protocol >= 2193) output = body;
            else if (move(body, output) != PlayerMovementConversionStatus::Converted)
                throw std::runtime_error("MovePlayer rejected");
            if (output != load(protocol, protocol, "move", scenario)) {
                std::cerr << protocol << " MovePlayer mode " << scenario << '\n';
                return 1;
            }
        }
        for (int scenario = 0; scenario < 5; ++scenario) {
            const auto input = load(protocol, protocol, "transaction", scenario);
            const auto expected = load(2225, protocol, "transaction", scenario);
            std::string output;
            if (!projectTransaction(protocol, input, output, items))
                throw std::runtime_error(std::to_string(protocol) + " rejected shield transaction " + std::to_string(scenario));
            if (output != expected)
                throw std::runtime_error(std::to_string(protocol) + " changed shield transaction " + std::to_string(scenario));
        }
        checkDeltas(protocol);
        std::cout << protocol << ' ' << cases << " PlayerAuthInput cases, 5 shield transactions, 4 MovePlayer modes and 1024 actor deltas OK\n";
    }
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
