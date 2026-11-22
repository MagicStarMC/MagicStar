#include "MagicStar/PacketAdapters/p2168_ingress.h"
#include "MagicStar/PacketAdapters/p2193_shared_play.h"
#include "MagicStar/PacketAdapters/p2193_world_content.h"
#include "MagicStar/PacketAdapters/p2168_map.h"

#include <stdexcept>
#include <string>
#include <string_view>

namespace magicstar::tests {
namespace {

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void checkP2168IngressPreparation() {
    using namespace packet_adapters;
    using Commit = P2168IngressCommit;
    const P2168IngressPlayerView player{12, 34, std::string_view{"verified-player"}};
    const P2168TransactionResolvers noBindings{};
    const auto prepare = [&](std::uint32_t header, std::string_view body,
                             const P2168IngressPlayerView& sender) {
        std::string frame;
        wire::appendVarUInt32(frame, header);
        const auto headerSize = frame.size();
        frame.append(body);
        return PrepareP2168IngressPayload(frame, header, headerSize, sender, noBindings);
    };
    const auto handshake = prepare(4, {}, {});
    require(handshake.commit == Commit::CurrentBinding && !handshake.replacement,
            "the handshake uses the current binding gate and preserves the original frame");
    require(prepare(4, "trailing", {}).commit == Commit::Unaccepted,
            "a malformed handshake must use the failure policy");
    const auto cache = prepare(129, std::string_view("\x01", 1), {});
    require(cache.commit == Commit::CurrentBinding &&
                cache.replacement == std::string("\x81\x01\0", 3),
            "cache negotiation rewrites only the body after the canonical header");
    require(prepare(135, {}, {}).commit == Commit::Unaccepted,
            "cache blob replies follow the existing unsupported policy");
    const auto request = prepare(60, std::string_view("\x03", 1), player);
    require(request.commit == Commit::CurrentPlayer && !request.replacement,
            "difficulty requires a current player with the original body");
    require(prepare(60 | 0x400U, std::string_view("\x03", 1), player).commit == Commit::Unaccepted &&
                prepare(60, std::string_view("\x03", 1), {}).commit == Commit::Unaccepted,
            "the player route requires primary and published runtime identity");
    const auto block = std::string(3, '\0') + std::string("\x0a\0\x03\0\x02\0", 6);
    require(prepare(56, block, player).commit == Commit::BoundPlayer &&
                prepare(56, block, P2168IngressPlayerView{12, 34, {}}).commit == Commit::Unaccepted,
            "block actor data requires a bound player and the live identity check");
    const auto disconnect = prepare(5, std::string_view("\0\x01", 2), {});
    require(disconnect.commit == Commit::ConnectionService && !disconnect.replacement &&
                prepare(5, {}, {}).commit == Commit::Discard,
            "well-formed terminal control uses the connection gate and invalid control is discarded");
    for (auto id : {94U, 156U, 305U}) {
        require(prepare(id, {}, {}).commit == Commit::Discard, "explicit no-data route");
    }
    for (auto id : {18U, 27U, 30U, 701U}) {
        require(prepare(id, {}, player).commit == Commit::Unaccepted,
                "unsupported frames reach the phase-aware router");
    }
}

} // namespace

void runSharedPlayPacketsTests() {
    using namespace packet_adapters;
    checkP2168IngressPreparation();
    const auto is_notification = [](std::uint32_t id) {
        return P2193SharedPlayNotificationBody(id) != P2193NotificationBody::Unrouted;
    };
    require(is_notification(108) && !IsP2193SharedPlayRequest(108),
            "scoreboard must remain server-owned");
    require(is_notification(100) && !IsP2193SharedPlayRequest(100)
                && !is_notification(101),
            "form open and form reply have different directions");
    require(is_notification(164) && is_notification(331),
            "checked debug presentation must use the shared notification route");
    require(!is_notification(190) && !is_notification(353),
            "pending layouts must remain outside the verified shared route");

    constexpr std::string_view absent("\x07\x00\x00", 3);
    constexpr std::string_view response("\x07\x01\x02[]\x00", 6);
    constexpr std::string_view cancel("\x07\x00\x01\x01", 4);
    constexpr std::string_view both("\x07\x01\x02[]\x01\x00", 7);
    for (auto body : {absent, response, cancel, both}) {
        require(ValidateP2193SharedPlayRequest(101, body), "known form optionals should forward");
        require(!ValidateP2193SharedPlayRequest(101, body.substr(0, body.size() - 1)),
                "truncated form reply should be discarded");
    }
    require(!ValidateP2193SharedPlayRequest(101, std::string_view("\x07\x00\x01\x02", 4)),
            "unknown cancel reason should be discarded");
    require(!ValidateP2193SharedPlayRequest(101, std::string_view("\x07\x00\x00\x00", 4)),
            "form reply must consume the complete body");
    require(ValidateP2193SharedPlayRequest(102, {}) && !ValidateP2193SharedPlayRequest(102, "x"),
            "server settings request must be empty");
    require(ValidateP2193SharedPlayRequest(60, std::string_view("\x03", 1))
                && !ValidateP2193SharedPlayRequest(60, std::string_view("\x04", 1))
                && !ValidateP2193SharedPlayRequest(60, std::string_view("\x83\x00", 2)),
            "difficulty is a canonical unsigned value from zero through three");
    for (auto id : {62U, 105U}) {
        require(is_notification(id)
                    && ValidateP2193SharedPlayRequest(id, std::string_view("\x0c", 1))
                    && !ValidateP2193SharedPlayRequest(id, std::string_view("\x01", 1)),
                "game type uses the supported signed enum subset in both directions");
    }
    std::string close("\x02\x25\x01", 3);
    require(ValidateP2193SharedPlayRequest(47, close), "2193 container close can name type 37");
    require(!ValidateP2168ContainerClose(close), "2168 container close must still reject type 37");
    close[1] = '\x26';
    require(!ValidateP2193SharedPlayRequest(47, close), "2193 cannot name type 38");
    close[1] = '\x25';
    close[2] = '\x02';
    require(!ValidateP2193SharedPlayNotification(47, close), "container close flag must be canonical");
    require(ValidateP2193SharedPlayNotification(46, std::string_view("\x02\x25\x00\x00\x00\x00", 6))
                && !ValidateP2193SharedPlayNotification(46, std::string_view("\x02\x26\x00\x00\x00\x00", 6)),
            "container open must require a target container kind");
    require(ValidateP2193SharedPlayNotification(307, std::string_view("\x0c\x06\x00\x06\x06", 5))
                && !ValidateP2193SharedPlayRequest(307, std::string_view("\x0e\x06\x00\x06\x06", 5)),
            "inventory options must preserve the shared enum bounds");
    std::string effect("\x01\x01\x4a\x02\x01\x04\x00\x01", 8);
    require(ValidateP2193SharedPlayNotification(28, effect), "effect 37 should be delivered");
    effect[2] = '\x4c';
    require(!ValidateP2193SharedPlayNotification(28, effect), "effect 38 has no 2193 representation");
    effect[2] = '\x02';
    effect[1] = '\x04';
    require(!ValidateP2193SharedPlayNotification(28, effect), "unknown effect operations should be omitted");

    auto sound = std::string("\x04step", 5) + std::string(12, '\0') +
        std::string("\x01\0\0\0", 4) + std::string(8, '\xff') + '\0';
    require(ValidateP2193SharedPlayRequest(123, sound)
                && ValidateP2193SharedPlayNotification(123, sound),
            "an unbound, verified movement sound should pass both directions");
    sound[sound.size() - 9] = '\x21';
    require(!ValidateP2193SharedPlayRequest(123, sound)
                && ValidateP2193SharedPlayNotification(123, sound),
            "a client cannot attach another actor's sound identity");
    sound[17] = '\x04';
    require(!ValidateP2193SharedPlayNotification(123, sound),
            "a block or item dependent sound extra needs projection evidence");

    const auto block = std::string(3, '\0') + std::string("\x0a\0\x03\0\x02\0", 6);
    require(ValidateP2193BlockActorData(block), "an ordinary network NBT compound should pass");
    auto unknown = block;
    unknown[5] = '\x0c';
    require(!ValidateP2193BlockActorData(unknown), "native block NBT rejects tag 12");
    const auto long_list = std::string(3, '\0') + std::string("\x0a\0\x09\0\x0c\0\0", 7);
    require(!ValidateP2193BlockActorData(long_list), "native block NBT also rejects empty tag-12 lists");

    auto map = std::string(8, '\0') + std::string("\x01\x01\x02\0\0\0\0\0", 8)
             + std::string("\x01\x01\x1d", 3) + std::string(13, '\0');
    require(ValidateP2193Map(map), "2193 should accept Other and the marker added after 2168");
    std::string old_map;
    require(ConvertP2225MapToP2168(map, old_map) == P2168MapStatus::kProjectedMarkers
                && old_map[18] == 7 && map[18] == 29,
            "the 2168 and 2193 marker policies must remain independent");
    map[18] = '\x1e';
    require(!ValidateP2193Map(map), "unknown map marker must be refused");

}

} // namespace magicstar::tests
