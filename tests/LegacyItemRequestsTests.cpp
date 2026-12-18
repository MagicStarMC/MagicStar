#include "MagicStar/PacketAdapters/P1001/P1001AnvilDamage.h"
#include "MagicStar/PacketAdapters/P1001/P1001Ingress.h"
#include "MagicStar/PacketAdapters/P121/P121Gameplay.h"

#include <stdexcept>
#include <string>
#include <string_view>

namespace magicstar::tests {
namespace {

using namespace packet_adapters;
using namespace std::string_view_literals;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void checkPreserved(std::uint32_t id, std::string_view body) {
    std::string header;
    wire::appendVarUInt32(header, id);
    const auto valid = [&](std::string_view candidate, std::uint64_t runtime) {
        return ValidateP1001GameplayRequest(id, header + std::string(candidate), candidate, runtime);
    };
    require(valid(body, 42) && !valid(body, 0), "item request must have a bound player");
    for (std::size_t i = 0; i < body.size(); ++i)
        require(!valid(body.substr(0, i), 42), "accepted truncated item request");
    require(!valid(std::string(body) + '\0', 42), "accepted trailing item request bytes");
}

void checkAnvil(std::string_view unsignedY, std::string_view signedY) {
    const auto coordinates = [&](std::string_view y) {
        return std::string("\x81\x01", 2) + std::string(y) + "\x06";
    };
    const auto expected = coordinates(signedY);
    const auto early = '\xff' + coordinates(unsignedY);
    const std::string header("\x8d\x01", 2);
    const auto later = header + '\xff' + expected;
    std::string output;
    require(ConvertP924AnvilDamageToP2225(early, output) && output == expected &&
            ValidateP2168PlayerRequest(141, output, 42), "early anvil position changed");
    require(convertP1001AnvilDamageFrameToP2225(later, output) == AnvilDamageConversionStatus::Converted &&
            output == header + expected, "944/975 anvil header or position changed");
    for (std::size_t i = 0; i < early.size(); ++i)
        require(!ConvertP924AnvilDamageToP2225(std::string_view(early).substr(0, i), output),
                "accepted truncated early anvil request");
    for (std::size_t i = 0; i < later.size(); ++i)
        require(convertP1001AnvilDamageFrameToP2225(std::string_view(later).substr(0, i), output) !=
                AnvilDamageConversionStatus::Converted, "accepted truncated later anvil request");
    require(!ConvertP924AnvilDamageToP2225(early + '\0', output) &&
            convertP1001AnvilDamageFrameToP2225(later + '\0', output) != AnvilDamageConversionStatus::Converted &&
            output == header + expected, "invalid anvil request changed the output");
}

} // namespace

void runLegacyItemRequestsTests() {
    for (const auto id : {131U, 141U, 154U, 306U}) {
        require(ClassifyP975ClientPacket(id) == P975ClientRoute::World && !IsP944OnlyPacket(id),
                "item request requires an authenticated world route");
        for (const auto protocol : kP121SupportedProtocols)
            require(ClassifyP121ClientPacket(protocol, id) == P975ClientRoute::World, "missing 1.21 item route");
    }
    require(ClassifyP975ClientPacket(153) == P975ClientRoute::Discard, "tracking broadcast is server-owned");
    checkPreserved(131, "\xff\xff\xff\xff\xff\xff\xff\xff\xff\x01\x81\x01"sv);
    require(!ValidateP2168PlayerRequest(131, "\0\x81\0"sv, 42), "noncanonical second map ID");
    checkPreserved(154, "\0\xff\xff\xff\xff\x0f"sv);
    require(!ValidateP2168PlayerRequest(154, "\1\0"sv, 42), "unknown tracking action");
    const std::string xyz("\x01\0\0\0\xc0\xff\xff\xff\x03\0\0\0", 12);
    checkPreserved(306, xyz + std::string(2, '\0'));
    checkPreserved(306, xyz + "\x08\x01");
    require(!ValidateP2168PlayerRequest(306, xyz + "\x09\x01", 42) &&
            !ValidateP2168PlayerRequest(306, xyz + "\x08\x02", 42), "invalid crafter slot or boolean");
    checkAnvil("\xc0\xff\xff\xff\x0f"sv, "\x7f"sv); // -64
    checkAnvil("\x40"sv, "\x80\x01"sv); // 64
    checkAnvil("\0"sv, "\0"sv);
    std::string output = "unchanged";
    require(!ConvertP924AnvilDamageToP2225("\0\0\x80\x80\x80\x80\x10\0"sv, output) &&
            output == "unchanged", "overflowing unsigned anvil Y");
}

} // namespace magicstar::tests
