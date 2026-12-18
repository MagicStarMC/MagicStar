#include "MagicStar/PacketAdapters/Preview/PreviewBlockPassenger.h"
#include "MagicStar/PacketAdapters/Preview/PreviewConnectionControls.h"
#include "fixtures/SeatedPlayer.h"

#include <stdexcept>
#include <string>
#include <string_view>

namespace magicstar::tests {
namespace {

using namespace packet_adapters;
using namespace packet_adapters::preview_wire;
using namespace std::string_literals;
using namespace std::string_view_literals;
namespace controls = packet_adapters::preview_control;
namespace seats = packet_adapters::preview_passenger;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void checkDisconnect() {
    constexpr auto shared = "\xac\x02\0\x03" "a\0b\x02" "cd"sv;
    constexpr auto newReason = "\xbe\x02\1"sv;
    auto output = "prefix"s + std::string(shared);
    P2225DisconnectBody parsed{};
    require(controls::ProjectDisconnect(std::string_view(output).substr(6), WireModel::P2225, WireModel::P2259,
                                        output, parsed) && output == shared && parsed.reason == 150 &&
                parsed.has_messages,
            "shared disconnect preserves reason, encoded messages and aliased output");
    require(controls::InspectDisconnect(newReason, WireModel::P2259, parsed) &&
                parsed.reason == 159 && !parsed.has_messages,
            "inspect the preview's final documented disconnect reason");
    require(controls::ProjectDisconnect(newReason, WireModel::P2259, WireModel::P2225,
                                        output, parsed).disposition == BodyDisposition::CannotRepresent &&
                controls::InspectDisconnect(newReason, WireModel::P2225, parsed).disposition ==
                    BodyDisposition::InvalidBody &&
                output == shared && parsed.reason == 159,
            "distinguish unavailable and invalid reasons without changing previous outputs");
    require(controls::ProjectDisconnect(shared.substr(0, shared.size() - 1), WireModel::P2225, WireModel::P2259,
                                        output, parsed).disposition == BodyDisposition::InvalidBody &&
                output == shared && parsed.reason == 159,
            "validate both disconnect messages before publishing");
}

void checkAction() {
    const auto action = "\x2a\x1c"s + std::string(7, '\0');
    auto output = action;
    P2225PlayerActionBody parsed{};
    require(controls::ProjectPlayerAction(output, WireModel::P2225, WireModel::P2259, output, parsed) &&
                output == action && parsed.runtime_id == 42 && parsed.action == 14,
            "shared player action preserves the runtime, action and remaining wire fields");
    auto changed = action;
    changed[1] = '\x4c';
    require(controls::InspectPlayerAction(changed, parsed) && parsed.action == controls::kChangedPlayerAction &&
                controls::ProjectPlayerAction(changed, WireModel::P2259, WireModel::P2225,
                                              output, parsed).disposition == BodyDisposition::CannotRepresent &&
                output == action && parsed.action == controls::kChangedPlayerAction,
            "the two meanings of value 38 are available for inspection only");
    auto unnamed = action;
    unnamed[1] = '\x06';
    require(controls::ProjectPlayerAction(unnamed, WireModel::P2225, WireModel::P2259,
                                          output, parsed).disposition == BodyDisposition::CannotRepresent &&
                controls::ProjectPlayerAction(action + '\0', WireModel::P2225, WireModel::P2259,
                                              output, parsed).disposition == BodyDisposition::InvalidBody &&
                output == action && parsed.runtime_id == 42,
            "reject unnamed actions and incomplete layouts at their respective boundaries");
}

void checkSeatedPlayer() {
    constexpr auto packet = seats::PassengerPacket::AddPlayer;
    const auto expected = fixtures::playerWithBlockSeat("\0"sv);
    seats::PassengerLayout layout;
    for (char pose : {0, 1, 2}) {
        auto player = fixtures::playerWithBlockSeat(fixtures::blockSeat(pose));
        require(seats::ProjectBlockPassenger(player, packet, WireModel::P2225, WireModel::P2259, player, layout) &&
                    player == expected && layout.pose == pose, "2259 lost seated player or device suffix");
        require(seats::InspectBlockPassenger(player, packet, WireModel::P2259, layout) && !layout.pose,
                "2259 must read the converted player with no invented block or pack identity");
    }
    auto invalid = fixtures::playerWithBlockSeat(fixtures::blockSeat(3));
    std::string output = "unchanged";
    require(!seats::ProjectBlockPassenger(invalid, packet, WireModel::P2225, WireModel::P2259, output, layout) &&
                output == "unchanged", "2259 accepted an invalid pose");
}

void checkPassenger() {
    constexpr auto packet = seats::PassengerPacket::SetPassengerOfBlock;
    const auto clear = "\x53\0"s;
    auto output = clear;
    seats::PassengerLayout layout;
    require(seats::ProjectBlockPassenger(output, packet, WireModel::P2225, WireModel::P2259, output, layout) &&
                output == clear && layout.actor_unique_id == -42 && !layout.pose &&
                layout.offset == 1 && layout.end == 2,
            "an absent seat keeps the exact owner and passes both layouts");

    const auto seat = "\x53\1\0\x80\1\0"s + std::string(20, '\0') + '\1';
    constexpr auto uuid = "\0\x01\x02\x03\x04\x05\x06\x07\x08\x09\x0a\x0b\x0c\x0d\x0e\x0f"sv;
    auto extended = seat + "\1\2\3\4\5\6\7\10"s + std::string(uuid);
    require(seats::InspectBlockPassenger(seat, packet, WireModel::P2225, layout) &&
                layout.pose == 1 && !layout.block_type &&
                seats::ProjectBlockPassenger(seat, packet, WireModel::P2225, WireModel::P2259,
                                              output, layout).disposition == BodyDisposition::CannotRepresent &&
                output == clear,
            "a present 2225 seat has no verified block and pack identity to project");
    require(seats::InspectBlockPassenger(extended, packet, WireModel::P2259, layout) &&
                layout.actor_unique_id == -42 && layout.pose == 1 && layout.offset == 1 &&
                layout.end == extended.size() && layout.block_type == 0x0807060504030201ULL,
            "inspect the complete preview seat fields");
    const auto preview = extended;
    const auto compact = extended.substr(0, extended.size() - 1);
    extended.assign(extended.size(), '\0');
    require(std::string_view(layout.pack_uuid.data(), layout.pack_uuid.size()) == uuid &&
                seats::ProjectBlockPassenger(compact, packet, WireModel::P2259, WireModel::P2225,
                                              output, layout).disposition == BodyDisposition::InvalidBody &&
                std::string_view(layout.pack_uuid.data(), layout.pack_uuid.size()) == uuid && output == clear,
            "own the UUID bytes and preserve them when a subsequent body is incomplete");

    require(seats::ProjectBlockPassenger(preview, packet, WireModel::P2259, WireModel::P2225,
                                          output, layout).disposition == BodyDisposition::CannotRepresent &&
                output == clear,
            "a preview seat requires verified identity semantics before down-projection");
}

} // namespace

void runPreviewWorldControlsTests() {
    checkDisconnect();
    checkAction();
    checkSeatedPlayer();
    checkPassenger();
}

} // namespace magicstar::tests
