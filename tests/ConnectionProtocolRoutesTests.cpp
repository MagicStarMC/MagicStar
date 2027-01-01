#include "MagicStar/ConnectionProtocolRoutes.h"
#include "MagicStar/PacketAdapters/Common/LoginFrame.h"
#include "MagicStar/PacketAdapters/Common/LegacyInitialLoading.h"
#include "MagicStar/PacketAdapters/P2225/P2225Disconnect.h"
#include "MagicStar/ProtocolRegistry.h"
#include "MagicStar/PacketAdapters/P120/P622ResourcePacks.h"
#include "MagicStar/PacketAdapters/P120/P630ResourcePacks.h"
#include "MagicStar/PacketAdapters/P120/P649ResourcePacks.h"
#include "MagicStar/PacketAdapters/P120/P662ResourcePacks.h"
#include "MagicStar/PacketAdapters/P120/P671ResourcePacks.h"
#include "MagicStar/PacketAdapters/P120/P120Pre662Movement.h"
#include "MagicStar/PacketAdapters/P120/P622ChunkDelivery.h"
#include "MagicStar/PacketAdapters/P120/P630ChunkDelivery.h"
#include "MagicStar/PacketAdapters/P120/P649ChunkDelivery.h"
#include "MagicStar/PacketAdapters/P120/P662ChunkDelivery.h"
#include "MagicStar/PacketAdapters/P120/P671PostPackControl.h"
#include "MagicStar/PacketAdapters/P120/P671LevelChunk.h"
#include "MagicStar/PacketAdapters/P120/P671BiomeDefinitions.h"
#include "MagicStar/Runtime/IngressConnections.h"
#include "MagicStar/Runtime/MixedNativeLane.h"
#include "MagicStar/Runtime/P120NativeSpawnStage.h"
#include "MagicStar/Runtime/P120ReadOnlyTerrainSession.h"
#include "MagicStar/Runtime/P2193WorldPublication.h"

#include <array>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace magicstar::tests {
namespace {

void require(bool condition, char const* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

struct FixturePeer {};
struct FixtureIngress {
    std::weak_ptr<FixturePeer> peer;
    SessionIdentity identity;
    std::uint64_t sequence = 0;
    int protocol = 0;
    LatestLoginState loginState = LatestLoginState::None;
    P2193WorldPublication p2193World{};
    MixedNativeLane lane = MixedNativeLane::Other;
    packet_adapters::LegacyInitialLoading initialLoading{};
    std::optional<std::uint64_t> authenticated_player{};
};
using FixtureConnections = IngressConnections<FixturePeer, FixtureIngress>;

constexpr std::array kRakProtocols{589, 594, 618, 622, 630, 649, 662, 671,
                                   685, 686, 712, 729, 748, 766, 776, 786, 800, 818, 819, 827,
                                   844, 859, 860, 898, 924, 944, 975, 1001, 2168, 2193};

template<class Exchange>
void checkP120Packs(int protocol, std::string version, std::size_t offerBytes, std::size_t tailBytes) {
    using namespace packet_adapters;
    using namespace std::string_literals;
    using Lane = MixedNativeLane;
    ProtocolRegistry registry;
    require(registry.isKnown(protocol) && !registry.isEnabled(protocol) && CompatibilityPolicy{}.allows(protocol) &&
            !UsesP944ItemBinding(protocol) && OwnsLatestIngress(protocol, LatestLoginState::Forwarded) &&
            AllowsMixedNativeLane(true, protocol, Lane::RakNet, true) &&
            !AllowsMixedNativeLane(true, protocol, Lane::NetherNet, true) &&
            !AllowsMixedNativeLane(true, protocol, Lane::RakNet, false), "1.20 requires its own primary RakNet route");
    Exchange packs;
    using Kind = P671PackServerPacket;
    std::string out = "unchanged";
    const std::string offer(22, '\0'), stack(9, '\0'), success(4, '\0');
    const auto factoryOffer = std::string(20, '\0') + "\x05" "0.0.0\0"s;
    auto nonemptyVersion = factoryOffer;
    nonemptyVersion[21] = '1';
    auto nonemptyTemplate = factoryOffer;
    nonemptyTemplate[4] = 1;
    require(!packs.prepareNativeSend(Kind::LoginSuccess, success, out) &&
            !packs.acceptClientHandshakeReply("\x04") && !packs.forwardClientReply("\x81\x01\0"s, out) &&
            !packs.prepareNativeSend(Kind::Info, offer, out) && packs.beginNativeHandshakeSend() &&
            !packs.beginNativeHandshakeSend() && !packs.prepareNativeSend(Kind::LoginSuccess, success, out) &&
            !packs.acceptClientHandshakeReply("\x04\0"s) && packs.acceptClientHandshakeReply("\x04") &&
            !packs.acceptClientHandshakeReply("\x04") && !packs.stackConfirmed() && out == "unchanged",
            "handshake must not grant login or replay");
    require(!packs.prepareNativeSend(Kind::LoginSuccess, "\0\0\0\1"s, out) && out == "unchanged" &&
            packs.prepareNativeSend(Kind::LoginSuccess, success, out) && out == success &&
            !packs.prepareNativeSend(Kind::LoginSuccess, success, out) &&
            packs.forwardClientReply("\x81\x01\x01"s, out) && out == "\x81\x01\0"s &&
            !packs.forwardClientReply("\x81\x01\0"s, out) &&
            !packs.prepareNativeSend(Kind::Info, "\1"s + offer.substr(1), out) &&
            !packs.prepareNativeSend(Kind::Info, nonemptyVersion, out) &&
            !packs.prepareNativeSend(Kind::Info, nonemptyTemplate, out) &&
            packs.prepareNativeSend(Kind::Info, factoryOffer, out) && out == std::string(offerBytes, '\0') &&
            !packs.forwardClientReply("\x08\x04\0\0"s, out) &&
            packs.forwardClientReply("\x08\x03\0\0"s, out) &&
            packs.prepareNativeSend(Kind::Stack, stack, out) && out == "\0\0\0\x07"s + version + std::string(tailBytes, '\0') &&
            packs.forwardClientReply("\x08\x04\0\0"s, out) && packs.stackConfirmed() &&
            !packs.forwardClientReply("\x08\x04\0\0"s, out), "1.20 must acknowledge the genuine vanilla stack once");
}

void checkP120InitialLoading() {
    using namespace packet_adapters;
    using namespace std::string_literals;
    const std::string position(12, '\0');
    const auto ready = position + "\x01\xac\x02"s;
    const auto reply = "\x2d"s + position + "\x02\xac\x02"s;
    const auto init = "\x71\xac\x02"s;
    require(IsP120ServerRespawn(position + "\0\0"s, 300) && IsP120ServerRespawn(ready, 300) &&
            IsP120ServerRespawn(position + "\1\0"s, 300) && !IsP120ServerRespawn(ready, 301) &&
            !IsP120ServerRespawn(ready, 0) && !IsP120ServerRespawn(reply.substr(1), 300) &&
            !IsP120ServerRespawn(ready + 'x', 300), "server respawn must be searching or ready for this actor");
    LegacyInitialLoading invalid;
    auto nonFinite = reply;
    nonFinite[3] = static_cast<char>(0x80);
    nonFinite[4] = 0x7f;
    for (const auto& bad : {"\x2d"s + ready, "\x2d"s + position + "\2\0"s, reply + 'x', nonFinite,
                            "\xad\x08"s + reply.substr(1), "\xad\0"s + reply.substr(1), init,
                            std::string(kP2225InitialLoadingEndFrame)})
        require(!AcceptP120InitialRespawn(invalid, bad, 300), "invalid client respawn changed loading");
    for (std::size_t n = 0; n < reply.size(); ++n)
        require(!AcceptP120InitialRespawn(invalid, reply.substr(0, n), 300), "truncated respawn accepted");
    require(!AcceptP120InitialRespawn(invalid, reply, 301) && !AcceptP120InitialRespawn(invalid, reply, 0) &&
            invalid.awaitingRespawn(), "foreign or unbound respawn consumed the confirmation");
    P120ReadOnlyTerrainSession preview;
    preview.arm();
    require(!preview.acceptsIngress(45) && !preview.acceptsIngress(312) && preview.acceptsIngress(113),
            "read-only terrain must keep its world reset restriction");
    LegacyInitialLoading initOnly;
    initOnly.confirmInitialization();
    require(!initOnly.pendingEnd(), "initialization alone must not synthesize a loading end");
    initOnly.observeNativeInitialization();
    require(!AcceptP120InitialRespawn(initOnly, reply, 300) && !initOnly.pendingEnd(),
            "a later death must not finish the initial join");
    require(!NeedsLegacyInitialLoadingEnd(617) && !NeedsLegacyInitialLoadingEnd(623) &&
            !NeedsLegacyInitialLoadingEnd(712) && !NeedsLegacyInitialLoadingEnd(2225),
            "loading completion escaped its protocol set");

    for (int protocol : kP120Protocols) {
        for (bool initFirst : {false, true}) {
            FixtureConnections connections;
            SessionMap<std::string> sessions;
            const SessionIdentity identity{"raknet:120", "connection"};
            auto peer = std::make_shared<FixturePeer>();
            const auto bind = [&] {
                const auto sequence = connections.bind(peer, {{}, identity, 0, protocol, LatestLoginState::Forwarded});
                require(sequence && sessions.begin(identity.ownerKey, protocol, identity.connectionToken) ==
                            SessionInsertResult::Inserted && sessions.markLoginForwarded(
                                identity.ownerKey, identity.connectionToken, protocol), "fixture login failed");
                return FixtureConnections::Selection{protocol, *sequence, peer, identity};
            };
            const auto route = bind();
            auto& loading = connections.findUnique(route)->initialLoading;
            const auto accept = [&](const auto& selected) {
                auto* record = connections.findUnique(selected);
                return record && sessions.isAuthenticated(identity.ownerKey, identity.connectionToken, protocol) &&
                       AcceptP120InitialRespawn(record->initialLoading, reply, 300);
            };
            require(!accept(route) && sessions.markAuthenticated(identity.ownerKey, identity.connectionToken),
                    "forwarded login alone admitted respawn");
            if (!initFirst) require(accept(route) && !loading.pendingEnd(), "respawn alone completed loading");
            if (protocol < 662) {
                P120NativeSpawnStage spawn;
                require(!IsP120Pre662InitialisedFrame(protocol, init, 300, spawn.spawnSubmitted(), false) &&
                        !spawn.forwardClientAcknowledgement(), "early init before PlayerSpawn");
                spawn.publisherSubmitted();
                spawn.columnSubmitted(false);
                require(spawn.reserveActualSpawn(true) == P120SpawnReservation::Reserved, "spawn not reserved");
                spawn.finishActualSpawn(true);
                require(IsP120Pre662InitialisedFrame(protocol, init, 300, spawn.spawnSubmitted(), false) &&
                        spawn.forwardClientAcknowledgement() && !spawn.forwardClientAcknowledgement(),
                        "early protocol must acknowledge actual spawn once");
            } else {
                require(!InspectP671PostPackControl(init, 300, false, false) &&
                        !InspectP671PostPackControl(init, 301, true, false) &&
                        !InspectP671PostPackControl(init, 300, true, true) &&
                        InspectP671PostPackControl(init, 300, true, false) == P671PostPackControl::Initialised,
                        "662/671 require the current spawned actor exactly once");
            }
            loading.confirmInitialization();
            if (initFirst) require(!loading.pendingEnd() && accept(route), "init-first join lost respawn");
            loading.observeNativeInitialization();
            require(!accept(route) && loading.pendingEnd(), "double confirmation must survive the next tick");
            loading.finish();
            require(!loading.pendingEnd() && !accept(route), "loading end replayed");
            require(connections.eraseExact(route) == IngressGenerationRemoval::LastIdentityBinding &&
                    sessions.erase(identity.ownerKey, identity.connectionToken), "old connection not released");
            const auto fresh = bind();
            require(sessions.markAuthenticated(identity.ownerKey, identity.connectionToken) && !accept(route) &&
                    accept(fresh) && !connections.findUnique(fresh)->initialLoading.pendingEnd(),
                    "reused peer inherited loading state or accepted the old generation");
        }
    }
}

void checkP120Bootstrap() {
    using namespace packet_adapters;
    using namespace std::string_literals;
    checkP120Packs<P622PackExchange>(622, "1.20.40", 8, 5);
    checkP120Packs<P630PackExchange>(630, "1.20.50", 8, 5);
    checkP120Packs<P649PackExchange>(649, "1.20.60", 8, 5);
    checkP120Packs<P662PackExchange>(662, "1.20.70", 9, 5);
    checkP120Packs<P671PackExchange>(671, "1.20.80", 9, 6);
    static_assert(HasP120Pre662ProvenPlayerCorrection(622) && HasP120Pre662ProvenPlayerCorrection(630) &&
                  HasP120Pre662ProvenPlayerCorrection(649) && !HasP120Pre662ProvenPlayerCorrection(662));
    const auto correction = std::string(34, '\0') + "\x01\xac\x02"s;
    std::string projected;
    require(ProjectP2225PlayerCorrectionToP120Pre662(630, correction, projected) &&
                projected == std::string(24, '\0') + "\x01\xac\x02"s &&
            ProjectP2225PlayerCorrectionToP120Pre662(649, correction, projected) &&
                projected == std::string(24, '\0') + "\x01\xac\x02\0"s,
            "649 appends prediction type after the complete tick");
    static_assert(!P120ReadinessBit(617) && !P120ReadinessBit(623) && !P120ReadinessBit(685));
    require(!UsesLegacyWorldIdentity(617) && !ProtocolRegistry{}.isKnown(617), "unknown protocols stay closed");
    for (int status = -1; status <= 10; ++status)
        require(IsP120LoginFailure(status) == (status > 0 && status <= 9 && status != 3),
                "terminal PlayStatus must never skip login or spawn checks");
    std::string reason;
    require(ProjectP2225DisconnectToP120("\x5c\0\3bad\2ok"s, reason) && reason == "\x5c\0\2ok"s &&
            ProjectP2225DisconnectToP120("\xe8\1\1"s, reason) && reason == "\xe8\1\1"s &&
            ProjectP2225DisconnectToP120("\xea\1\0\3bye\0"s, reason) && reason == "\0\0\3bye"s &&
            !ProjectP2225DisconnectToP120("\x5c\0\3bad\2x"s, reason) && reason == "\0\0\3bye"s,
            "1.20 must use one filtered disconnect message and a known reason");
    unsigned mask = 0;
    for (int protocol : kP120Protocols) {
        require(NeedsLegacyInitialLoadingEnd(protocol), "1.20 lacks a native loading-end packet");
        const auto bit = P120ReadinessBit(protocol);
        require(bit && !(bit & (bit - 1)) && !(mask & bit), "1.20 readiness must be independent");
        mask |= bit;
        const auto login = [protocol](std::string_view request) {
            auto frame = "\x01\0\0"s + static_cast<char>(protocol >> 8) + static_cast<char>(protocol);
            wire::appendVarUInt32(frame, static_cast<std::uint32_t>(request.size()));
            return frame.append(request);
        };
        const auto request = "\x0c\0\0\0{\"chain\":[]}\x80\0\0\0"s + std::string(128, 'x');
        auto frame = login(request);
        const auto original = frame;
        const auto prefix = InspectLoginPrefix(frame, protocol);
        require(prefix.status == LoginFrameStatus::Ready && prefix.protocol_offset == 1 &&
                InspectLoginPrefix(frame, 685).status == LoginFrameStatus::Invalid &&
                InspectLoginPrefix(frame + '\0', protocol).status == LoginFrameStatus::Invalid,
                "1.20 login must match the negotiated version and length");
        SharedWriteLoginProtocolVersion(frame, prefix, ProtocolRegistry::kCanonicalProtocol);
        require(InspectLoginPrefix(frame, 2225).status == LoginFrameStatus::Ready &&
                frame == "\x01\0\0\x08\xb1"s + original.substr(5), "1.20 must preserve the opaque request");
        for (std::size_t n = 0; n < request.size(); ++n)
            require(InspectLoginPrefix(login(std::string_view(request).substr(0, n)), protocol).status ==
                    LoginFrameStatus::Invalid, "1.20 accepted a truncated Login member");
        for (const auto& invalid : {request + 'x', "\xff\xff\xff\xff"s + request, std::string(8, '\0'),
                                    request.substr(0, 16) + std::string(4, '\0')})
            require(InspectLoginPrefix(login(invalid), protocol).status == LoginFrameStatus::Invalid,
                    "1.20 accepted invalid Login field lengths");
        std::string control;
        if (protocol < 622) {
            require(ConvertLegacyDisconnectToP2225(protocol, "\0\3bye"s, control) && control == "\0\0\3bye\0"s &&
                    ConvertLegacyDisconnectToP2225(protocol, "\1"s, control) && control == "\0\1"s &&
                    !ConvertLegacyDisconnectToP2225(protocol, "\x1c\1"s, control) &&
                    !ConvertLegacyDisconnectToP2225(protocol, "\0\3by"s, control),
                    "through 1.20.30 disconnect starts with the hide flag");
            continue;
        }
        require(ConvertLegacyDisconnectToP2225(protocol, "\x1c\0\3bye"s, control) && control == "\x1c\0\3bye\0"s &&
                ConvertLegacyDisconnectToP2225(protocol, "\x1c\1"s, control) && control == "\x1c\1"s &&
                !ConvertLegacyDisconnectToP2225(protocol, "\xea\1\1"s, control) &&
                !ConvertLegacyDisconnectToP2225(protocol, "\x1c\0\3bye\0"s, control) &&
                !ConvertLegacyDisconnectToP2225(protocol, "\x1c\0\3by"s, control) && control == "\x1c\1"s,
                "1.20 disconnect must carry exactly one optional message");
    }
    std::string out;
    require(InspectP671PostPackControl("\x71\x2a", 42, true, false) == P671PostPackControl::Initialised &&
            !InspectP671PostPackControl("\x71\x2a", 43, true, false) &&
            !InspectP671PostPackControl("\x71\x2a", 42, false, false) &&
            !InspectP671PostPackControl("\x71\x2a", 42, true, true), "671 initialization must match the spawned actor");
    const auto payload = "\x01\x02"s + std::string(23, '\xff') + '\0';
    P671NativeBiomeCheck biomes;
    for (const auto& row : packet_adapters::detail::kP671BiomeFacts)
        require(biomes.accept(row.name, row.id), "671 reference biome rejected");
    require(biomes.accept("minecraft:pale_garden", 193) && biomes.accept("sulfur_caves", 194) &&
            !biomes.complete() && biomes.accept("dappled_forest", 195) && biomes.complete() &&
            !biomes.accept("unknown", 50) && !biomes.accept("", 51) && !biomes.accept("plains", 1) &&
            biomes.accept("", 50) && biomes.complete() && !biomes.accept("", 50),
            "only the observed unnamed slot may accompany a complete vanilla registry");
    auto invalid = "\x03\x06\0\0\x01\x06\0\0\x1a"s + payload + '\0';
    invalid[10] = 100; // ZigZag-encoded 50
    out = "preserved";
    require(ConvertP2225LevelChunkToP671(invalid, out) == P2225ChunkConversionStatus::Unsupported &&
            out == "preserved", "the native unnamed slot must never enter a 671 chunk");
    auto body = "\x03\x06\0\0\x01\x06\0\0\x1a"s + payload + '\0';
    using Status = P2225ChunkConversionStatus;
    const auto shortColumn = "\x03\x06\xfe\xff\xff\xff\x0f\x02\0\0\x1a"s + payload;
    const auto dimensioned = "\x03\x06\0\xfe\xff\xff\xff\x0f\x02\0\0\x1a"s + payload;
    require(ConvertP2225LevelChunkToP622(body, out, P622TerrainNetworkIds::StateHashes) == Status::Converted &&
            out == shortColumn &&
            ConvertP2225LevelChunkToP630(body, out, P630TerrainNetworkIds::StateHashes) == Status::Converted &&
            out == shortColumn, "622 and 630 require X/Z without a dimension field");
    require(ConvertP2225LevelChunkToP649(body, out, P649TerrainNetworkIds::StateHashes) == Status::Unsupported &&
            out == shortColumn &&
            ConvertP2225LevelChunkToP649(body, out, P649TerrainNetworkIds::PaletteOrdinals) == Status::Converted &&
            out == dimensioned && ConvertP2225LevelChunkToP662(body, out) == Status::Converted &&
            out == dimensioned, "649 requires ordinals and 649/662 include the dimension field");
    require(ConvertP2225LevelChunkToP622(invalid, out, P622TerrainNetworkIds::StateHashes) == Status::Unsupported &&
            ConvertP2225LevelChunkToP630(invalid, out, P630TerrainNetworkIds::StateHashes) == Status::Unsupported &&
            ConvertP2225LevelChunkToP649(invalid, out, P649TerrainNetworkIds::PaletteOrdinals) == Status::Unsupported &&
            ConvertP2225LevelChunkToP662(invalid, out) == Status::Unsupported && out == dimensioned,
            "unnamed biome rejection must leave all 1.20 outputs intact");
    require(ConvertP2225LevelChunkToP671(body, body) == P2225ChunkConversionStatus::Converted &&
            body == "\x03\x06\0\xfe\xff\xff\xff\x0f\x02\0\0\x1a"s + payload,
            "671 limited column uses the highest occupied index");
}

void checkMixedNativeLanePolicy() {
    using Lane = MixedNativeLane;
    using Kind = MixedNativeProtocolClass;
    using Witness = MixedNativeWitness;
    require(kMixedNativeRoutes.size() == kRakProtocols.size() + 1, "one route per translated protocol");
    const auto check = [](int protocol, Lane expected, Witness witness) {
        const auto* row = FindMixedNativeRoute(protocol);
        require(CompatibilityPolicy::supports(protocol) && row && row->witness == witness &&
                    OwnsLatestIngress(protocol, LatestLoginState::Forwarded),
                "the route must identify the adapter's actual publication family");
        require(ClassifyMixedNativeProtocol(protocol) == Kind::CheckedPrototype &&
                    row->lane == expected && row->accepts(expected),
                "translated protocols require their own transport");
        require(UsesWitnessedMixedExternalRegistry(protocol) ==
                    (UsesP944ItemBinding(protocol) && !packet_adapters::P121EmbedsItemRegistry(protocol)),
                "only P944-family external registries share the registry and recipe tickets");
        for (const auto lane : {Lane::Other, Lane::RakNet, Lane::NetherNet}) {
            for (const bool primary : {false, true}) {
                require(AllowsMixedNativeLane(false, protocol, lane, primary),
                        "the disabled slice does not change existing admission policy");
                require(AllowsMixedNativeLane(true, protocol, lane, primary) ==
                            (primary && (lane == expected || (protocol == 2193 && lane == Lane::NetherNet))),
                        "only a primary client on a supported transport may enter");
                require(AllowsMixedNativeLane(true, 2225, lane, primary), "native admission remains BDS-owned");
            }
        }
    };
    for (const int protocol : kRakProtocols) {
        switch (protocol) {
        case 975: check(protocol, Lane::RakNet, Witness::P975Inventory); break;
        case 1001: check(protocol, Lane::RakNet, Witness::P1001StartGame); break;
        case 2168: check(protocol, Lane::RakNet, Witness::P2168World); break;
        case 2193: check(protocol, Lane::RakNet, Witness::JoiningWorld); break;
        default: check(protocol, Lane::RakNet, protocol <= 766 ? Witness::EmbeddedRegistry : Witness::ExternalRegistry);
        }
    }
    check(2259, Lane::NetherNet, Witness::ModernBootstrap);
    require(ClassifyMixedNativeProtocol(2225) == Kind::BdsOwned && !FindMixedNativeRoute(2225) &&
                AllowsMixedNativeLane(true, 2225, Lane::Other, false),
            "BDS-owned native clients bypass the translated prototype, including native subclients");
    for (const int protocol : {-1, 0, 820, 899, 2194, 2258, 2260, 9999}) {
        require(ClassifyMixedNativeProtocol(protocol) == Kind::Unknown && !FindMixedNativeRoute(protocol) &&
                    !CompatibilityPolicy::supports(protocol),
                "unknown or adjacent protocols cannot be inferred as a guarded translated route");
    }
}

void checkMixedNativeLaneOwnership(int rakProtocol, int replacementProtocol) {
    using Lane = MixedNativeLane;
    using Removal = IngressGenerationRemoval;
    using Phase = LatestLoginState;
    using Selection = FixtureConnections::Selection;
    FixtureConnections ingress;
    SessionMap<std::string> sessions;
    const SessionMap<std::string>::TimePoint now{};
    // Identical fixture tokens and the same numeric native identifier still
    // belong to different transport namespaces in one ingress/session ledger.
    const SessionIdentity rak{"raknet:42", "first-token"};
    const SessionIdentity nether{"nethernet:0:42", "first-token"};
    const auto rakPeer = std::make_shared<FixturePeer>();
    const auto netherPeer = std::make_shared<FixturePeer>();

    const auto bind = [&](int protocol, Lane lane, bool primary, const SessionIdentity& identity,
                          const std::shared_ptr<FixturePeer>& peer) -> std::optional<Selection> {
        if (!AllowsMixedNativeLane(true, protocol, lane, primary)) return std::nullopt;
        const auto seq = ingress.bind(peer, {{}, identity, 0, protocol, Phase::AwaitingLogin, {}, lane});
        require(seq.has_value(), "validated native peer must receive a generation");
        require(sessions.begin(identity.ownerKey, protocol, identity.connectionToken, now) ==
                    SessionInsertResult::Inserted, "only validated peers enter the shared session map");
        return Selection{protocol, *seq, peer, identity};
    };
    require(!bind(rakProtocol, Lane::Other, true, rak, rakPeer) &&
                !bind(rakProtocol, Lane::NetherNet, false, nether, netherPeer) &&
                (rakProtocol == 2193 || !bind(rakProtocol, Lane::NetherNet, true, nether, netherPeer)) &&
                !bind(rakProtocol, Lane::RakNet, false, rak, rakPeer) &&
                !bind(2259, Lane::RakNet, true, nether, netherPeer) &&
                !bind(2259, Lane::NetherNet, false, nether, netherPeer) &&
                !ingress.findPeer(rakPeer.get()) && !ingress.findPeer(netherPeer.get()) && sessions.size() == 0,
            "wrong lanes and subclients must not populate either ledger in the fixture");

    const auto firstRak = bind(rakProtocol, Lane::RakNet, true, rak, rakPeer);
    const auto firstNether = bind(2259, Lane::NetherNet, true, nether, netherPeer);
    require(firstRak && firstNether && firstRak->sequence != firstNether->sequence &&
                ingress.findUnique(*firstRak) && ingress.findUnique(*firstNether) &&
                sessions.size() == 2 && sessions.pendingCount() == 2,
            "both real policy lanes can coexist as independently pending fixtures");

    const auto forwarded = [&](const Selection& selected, Lane lane, bool primary) {
        auto* record = ingress.findUnique(selected);
        if (!record || record->loginState != Phase::AwaitingLogin || record->lane != lane ||
            !AllowsMixedNativeLane(true, selected.protocol, lane, primary)) return false;
        const auto& id = selected.connection_identity;
        if (!sessions.markLoginForwarded(id.ownerKey, id.connectionToken, selected.protocol, now)) return false;
        record->loginState = Phase::Forwarded;
        return true;
    };
    const auto nativeAccepted = [&](const Selection& selected) {
        const auto* record = ingress.findUnique(selected);
        if (!record || record->loginState != Phase::Forwarded) return false;
        const auto& id = selected.connection_identity;
        return sessions.markAuthenticated(id.ownerKey, id.connectionToken, now);
    };
    const auto authenticated = [&](const Selection& selected) {
        const auto& id = selected.connection_identity;
        return sessions.isAuthenticated(id.ownerKey, id.connectionToken, selected.protocol, now);
    };

    auto crossed = *firstRak;
    crossed.peer = netherPeer;
    require(!forwarded(crossed, Lane::RakNet, true) &&
                !forwarded(*firstRak, Lane::NetherNet, true) &&
                !forwarded(*firstNether, Lane::NetherNet, false) &&
                !nativeAccepted(*firstRak) && !nativeAccepted(*firstNether),
            "an exact generation on the correct transport is required before native handoff");
    require(forwarded(*firstRak, Lane::RakNet, true) &&
                forwarded(*firstNether, Lane::NetherNet, true) &&
                !authenticated(*firstRak) && !authenticated(*firstNether),
            "legal ingress and a forwarded login are not native authorization");
    require(nativeAccepted(*firstRak) && authenticated(*firstRak) && !authenticated(*firstNether) &&
                sessions.pendingCount() == 1,
            "one native success must not authenticate another transport's player");
    require(nativeAccepted(*firstNether) && authenticated(*firstNether), "each lane needs its own native acceptance");

    // A replacement may reach NetworkSettings before the first peer expires.
    // Admission sees the collision before acquiring a session for the new peer.
    for (const auto* incumbent : {&*firstNether, &*firstRak}) {
        auto duplicate = std::make_shared<FixturePeer>();
        const auto& id = incumbent->connection_identity;
        const auto lane = ingress.findUnique(*incumbent)->lane;
        const auto seq = ingress.bind(duplicate, {{}, id, 0, incumbent->protocol, Phase::None, {}, lane});
        require(seq && ingress.findIdentity(id).status == IngressIdentityStatus::Collision &&
                    !ingress.findUnique(*incumbent), "overlapping generations must block ambiguous routing");
        const Selection rejected{incumbent->protocol, *seq, duplicate, id};
        auto* record = ingress.findExact(rejected);
        require(record && record->loginState == Phase::None, "duplicate must not acquire the existing session");
        FixtureConnections::rejectLogin(*record, sessions);
        FixtureConnections::rejectLogin(*record, sessions);
        require(record->loginState == Phase::Closing && ingress.eraseExact(rejected) == Removal::IdentityRetained &&
                    ingress.findUnique(*incumbent) && authenticated(*firstRak) && authenticated(*firstNether) &&
                    sessions.size() == 2, "rejecting an unadmitted peer closed an authenticated session");
    }

    const auto close = [&](const Selection& selected) {
        if (ingress.eraseExact(selected) != Removal::LastIdentityBinding) return false;
        const auto& id = selected.connection_identity;
        return sessions.erase(id.ownerKey, id.connectionToken);
    };
    require(close(*firstRak) && ingress.findUnique(*firstNether) && authenticated(*firstNether),
            "closing one lane cannot retire the other lane");
    const auto replacement = bind(replacementProtocol, Lane::RakNet, true,
                                  {rak.ownerKey, "new-token"}, rakPeer);
    require(replacement && replacement->sequence > firstRak->sequence &&
                !close(*firstRak) && !nativeAccepted(*firstRak) && !authenticated(*replacement) &&
                ingress.findUnique(*replacement) && ingress.findUnique(*firstNether) &&
                authenticated(*firstNether) && sessions.size() == 2,
            "late close or authorization cannot cross a reused peer address or another lane");
    require(forwarded(*replacement, Lane::RakNet, true) && nativeAccepted(*replacement) &&
                authenticated(*replacement) && close(*firstNether) && authenticated(*replacement),
            "new generation and other transport tear down independently");
    // Reuse even the peer handle and token so that only the generation can reject the late close.
    const auto rejoined = bind(2259, Lane::NetherNet, true, nether, netherPeer);
    require(rejoined && rejoined->sequence > replacement->sequence && !close(*firstNether) &&
                !authenticated(*rejoined) && forwarded(*rejoined, Lane::NetherNet, true) &&
                nativeAccepted(*rejoined) && authenticated(*rejoined) && authenticated(*replacement),
            "NetherNet must authenticate again while the replacement RakNet peer remains online");
    FixtureConnections::rejectLogin(*ingress.findUnique(*rejoined), sessions);
    require(!authenticated(*rejoined) && authenticated(*replacement) && close(*rejoined) && close(*replacement) &&
                sessions.size() == 0, "rejecting an admitted login must close exactly the owned session");
}

void checkConcurrentRoutePairs() {
    using Lane = MixedNativeLane;
    using Phase = LatestLoginState;
    using Selection = FixtureConnections::Selection;
    struct Endpoint { int protocol; Lane lane; };
    std::vector<Endpoint> endpoints{{2225, Lane::RakNet}, {2225, Lane::NetherNet},
                                    {2193, Lane::NetherNet}, {2259, Lane::NetherNet}};
    for (const int protocol : kRakProtocols) endpoints.push_back({protocol, Lane::RakNet});
    for (const auto first : endpoints) for (const auto second : endpoints) {
        FixtureConnections ingress;
        const auto bind = [&](Endpoint endpoint, const char* number, const char* token,
                              std::shared_ptr<FixturePeer> peer) {
            const auto [protocol, lane] = endpoint;
            const SessionIdentity identity{
                std::string(lane == Lane::RakNet ? "raknet:" : "nethernet:0:") + number, token};
            const auto phase = protocol == 2225 ? Phase::None : Phase::Forwarded;
            require(AllowsMixedNativeLane(true, protocol, lane, true), "expected endpoint rejected");
            const auto sequence = ingress.bind(peer, {{}, identity, 0, protocol, phase, {}, lane});
            require(sequence.has_value(), "each endpoint must bind independently");
            return Selection{protocol, *sequence, peer, identity};
        };
        const auto left = bind(first, "1", "original", std::make_shared<FixturePeer>());
        const auto right = bind(second, "2", "original", std::make_shared<FixturePeer>());
        const auto retained = [&](Selection const& selected, Endpoint endpoint) {
            const auto* row = ingress.findUnique(selected);
            return row && row->lane == endpoint.lane && row->protocol == endpoint.protocol &&
                   OwnsLatestIngress(row->protocol, row->loginState) == (endpoint.protocol != 2225);
        };
        auto crossed = left;
        crossed.peer = right.peer;
        require(retained(left, first) && retained(right, second) && !ingress.findExact(crossed),
                "simultaneous recipients must resolve only to their own adapter or native path");
        require(ingress.eraseExact(left) == IngressGenerationRemoval::LastIdentityBinding &&
                    retained(right, second), "first departure must preserve the other recipient");
        const auto again = bind(first, "1", "reconnected", left.peer);
        require(again.sequence > right.sequence && !ingress.findExact(left) &&
                    retained(again, first) && retained(right, second),
                "reusing the peer after reconnect must invalidate only the old generation");
    }
}

void checkSpawnedPlayerBinding() {
    struct Player { std::uint64_t runtime_id; };
    struct Visit {
        bool spawnForwarded;
        bool startGameForwarded;
        std::uint64_t startGameRuntimeId;
        std::optional<Player> authenticated_player;
    };
    Visit visit{true, true, 123, {}};
    require(!HasMatchingSpawnedPlayer(visit), "UI requires a primary player");
    visit.authenticated_player = Player{123};
    require(HasMatchingSpawnedPlayer(visit), "authenticated and spawned UI recipient");
    const auto snapshot = visit;
    visit.authenticated_player = Player{124};
    require(!HasMatchingSpawnedPlayer(visit) && HasMatchingSpawnedPlayer(snapshot),
            "an older UI conversion must recheck its current player");
    require(!HasMatchingSpawnedPlayer(Visit{false, true, 123, Player{123}}) &&
            !HasMatchingSpawnedPlayer(Visit{true, false, 123, Player{123}}) &&
            !HasMatchingSpawnedPlayer(Visit{true, true, 0, Player{0}}),
            "spawn and announcement must both identify a nonzero player");
}

void checkNativeBroadcastRecipients() {
    using Selection = FixtureConnections::Selection;
    FixtureConnections ingress;
    const auto capture = [&](const Selection& route, const std::shared_ptr<FixturePeer>& peer) {
        return ingress.captureNativeBroadcast(route, peer, 2225);
    };
    const auto guest = std::make_shared<FixturePeer>();
    const auto resident = std::make_shared<FixturePeer>();
    const auto alias = std::shared_ptr<FixturePeer>(guest.get(), [](FixturePeer*) {});
    const Selection drift{0, 0, {}, {"nethernet:0:1", "ice-b"}};
    const auto unbound = capture(drift, guest);
    require(unbound.matches(capture(drift, guest)) && !capture(drift, {}).matches({}) &&
                !capture(drift, alias).matches(unbound) && !capture(drift, resident).matches(unbound),
            "a native-only broadcast must pin a live peer and its shared owner even before binding");

    const SessionIdentity rak{"raknet:2", "endpoint#3"};
    const SessionIdentity nether{"nethernet:0:1", "ice-a"};
    const auto stay = ingress.bind(resident, {{}, rak, 0, 2225});
    const auto join = ingress.bind(guest, {{}, nether, 0, 2225});
    require(stay && join, "native broadcast fixtures did not bind");
    const Selection rakRoute{2225, *stay, {}, rak};
    const Selection guestRoute{2225, *join, {}, nether};
    const auto original = capture(drift, guest);
    const auto survivor = capture(rakRoute, resident);
    require(original.matches(capture(guestRoute, guest)) && !original.matches(unbound) &&
                !capture(drift, alias).peer && !capture(rakRoute, guest).peer &&
                !capture({0, 0, {}, {"raknet:2", "different"}}, resident).peer &&
                !capture({0, 0, {}, {"nethernet:0:3", "ice-b"}}, guest).peer,
            "an ICE change may preserve only the same canonical peer and owner");

    const auto concurrent = std::make_shared<FixturePeer>();
    const auto occupied = ingress.bind(concurrent, {{}, drift.connection_identity, 0, 2259, LatestLoginState::Forwarded});
    require(occupied && !capture(drift, guest).peer && !capture(drift, concurrent).peer &&
                capture(guestRoute, guest).matches(original) && capture(rakRoute, resident).matches(survivor),
            "a translated peer claiming the outbound token during roster projection invalidates the fallback only");
    require(ingress.eraseExact({2259, *occupied, concurrent, drift.connection_identity}) ==
                IngressGenerationRemoval::LastIdentityBinding &&
                capture(drift, guest).matches(original) && !capture(drift, concurrent).matches(original),
            "the original recipient must still own the peer after a conflicting token is retired");

    require(ingress.eraseExact({2225, *join, guest, nether}) == IngressGenerationRemoval::LastIdentityBinding,
            "guest did not retire");
    require(!capture(guestRoute, guest).peer && !capture(drift, guest).matches(original),
            "teardown cannot downgrade a captured generation into an unbound broadcast");
    const auto rejoin = ingress.bind(guest, {{}, nether, 0, 2225});
    require(rejoin && !capture(guestRoute, guest).peer && !capture(drift, guest).matches(original) &&
                capture(rakRoute, resident).matches(survivor),
            "reentry on the same peer must invalidate only the old recipient");
    const auto duplicate = std::make_shared<FixturePeer>();
    require(ingress.bind(duplicate, {{}, nether, 0, 2225}) && !capture(drift, guest).peer &&
                !capture({2225, *rejoin, {}, nether}, guest).peer, "ambiguous native recipient");
    const auto translated = std::make_shared<FixturePeer>();
    require(ingress.bind(translated, {{}, {"nethernet:0:4", "old"}, 0, 2259, LatestLoginState::Forwarded}) &&
                !capture({0, 0, {}, {"nethernet:0:4", "new"}}, translated).peer,
            "endpoint drift must never bypass the 2259 adapter");
}

void checkIngressOwnership() {
    using Identity = IngressIdentityStatus;
    using Removal = IngressGenerationRemoval;
    using Phase = LatestLoginState;
    require(UsesLegacyWorldIdentity(2259) && !OwnsLatestIngress(2259, Phase::None) &&
                OwnsLatestIngress(2259, Phase::AwaitingLogin) && OwnsLatestIngress(2259, Phase::Prepared) &&
                OwnsLatestIngress(2259, Phase::Forwarded) && OwnsLatestIngress(2259, Phase::Closing) &&
                !OwnsLatestIngress(2225, Phase::Forwarded),
            "only admitted 2259 peers own translation through teardown, native 2225 peers never do");
    const SessionIdentity owner{"same-owner", "first-token"};
    const SessionIdentity replaced{"same-owner", "new-token"};
    FixtureConnections connections;
    auto original = std::make_shared<FixturePeer>();
    const auto first = connections.bind(original, {{}, owner, 0, 2193, Phase::Forwarded});
    require(first && !connections.bind(original, {{}, owner, 0, 2193}),
            "one raw peer may bind only once");
    const FixtureConnections::Selection claim{2193, *first, original, owner};
    auto alias = std::shared_ptr<FixturePeer>(original.get(), [](FixturePeer*) {});
    require(connections.findUnique(claim) &&
                !connections.findExact({2193, *first, alias, owner}) &&
                !connections.findExact({2193, *first + 1, original, owner}) &&
                !connections.findExact({2168, *first, original, owner}),
            "the pointer, shared owner, sequence and protocol all identify the claim");

    auto replacement = std::make_shared<FixturePeer>();
    const auto next = connections.bind(replacement, {{}, replaced, 0, 2168, Phase::Forwarded});
    require(next && *next > *first && connections.findUnique(claim) &&
                connections.findIdentity(replaced).status == Identity::Unique,
            "the same owner may have disjoint connection tokens");
    auto collision = std::make_shared<FixturePeer>();
    const auto collidingSequence = connections.bind(collision, {{}, owner, 0, 2225});
    require(collidingSequence && connections.findIdentity(owner).status == Identity::Collision &&
                !connections.findUnique(claim) && connections.findExact(claim),
            "all protocols count toward ambiguity while exact teardown stays possible");
    require(connections.eraseExact(claim) == Removal::IdentityRetained &&
                connections.eraseExact(claim) == Removal::Unmatched &&
                connections.findIdentity(owner).status == Identity::Unique,
            "closing one generation preserves a second binding of the same identity");
    auto rebinding = connections.bind(alias, {{}, owner, 0, 2193, Phase::Prepared});
    require(rebinding && *rebinding > *collidingSequence && !connections.findExact(claim),
            "a callback from a removed owner cannot act on a reused address");
    collision.reset();
    require(connections.findIdentity(owner).status == Identity::Collision,
            "an expired collision remains visible until the designated purge");
    connections.purgeExpired([](SessionIdentity const&) {
        require(false, "an expired collision cannot retire a live identity");
    });
    const FixtureConnections::Selection terminal{2193, *rebinding, alias, owner};
    require(connections.findUnique(terminal), "purge must remove weak-expired reverse entries");

    auto passive = std::make_shared<FixturePeer>();
    const auto witness = connections.bind(passive, {{}, owner, 0, 2225});
    require(witness.has_value(), "bind a live native collision witness");
    auto unadmitted = std::make_shared<FixturePeer>();
    require(connections.bind(unadmitted, {{}, {"passive", "token"}, 0, 2168}).has_value(),
            "bind a passive 2168 ingress record");
    require(connections.hasLoginOwners() && connections.closeForShutdown() == 4,
            "stop retains every live identity including collision witnesses");
    const auto* pending = connections.findExact(terminal);
    require(pending && pending->loginState == Phase::Closing && connections.hasLoginOwners() &&
                !connections.findUnique(terminal) && connections.findIdentity(owner).status == Identity::Collision,
            "terminal delivery must refuse an ambiguous retained 2193 owner");
    const FixtureConnections::Selection legacy{2168, *next, replacement, replaced};
    require(connections.findExact(legacy)->loginState == Phase::Closing &&
                connections.findPeer(unadmitted.get())->loginState == Phase::None,
            "owned 2168 routes enter closing and passive guards remain passive");
    require(connections.eraseExact({2225, *witness, passive, owner}) == Removal::IdentityRetained &&
                connections.findUnique(terminal), "exact native close releases only its own collision witness");
    require(connections.eraseExact(terminal) == Removal::LastIdentityBinding &&
                connections.eraseExact(legacy) == Removal::LastIdentityBinding && !connections.hasLoginOwners(),
            "closing generations retire independently without admitting passive peers");
}

void checkPairedIdentityLookup() {
    using Status = IngressIdentityStatus;
    const SessionIdentity shared{"raknet:1", "endpoint#1"};
    const SessionIdentity other{"raknet:1", "endpoint#2"};
    FixtureConnections connections;
    auto owner = std::make_shared<FixturePeer>();
    auto witness = std::make_shared<FixturePeer>();
    auto third = std::make_shared<FixturePeer>();
    const auto sequence = connections.bind(owner, {{}, shared, 0, 2193});
    require(sequence && connections.bind(witness, {{}, shared, 0, 2225}), "bind colliding pair");
    const FixtureConnections::Selection route{2193, *sequence, owner, shared};
    auto checkCollision = [&] {
        const auto found = connections.findIdentity(shared);
        require(found.status == Status::Collision && !found.address && !found.record &&
                    !connections.findUnique(route) && connections.findExact(route),
                "a collision cannot expose either route or block exact teardown");
    };
    checkCollision();
    require(connections.findIdentity(other).status == Status::Missing, "different token must miss");
    require(connections.bind(third, {{}, other, 0, 2259}).has_value(), "add distinct third route");
    checkCollision();
    require(connections.findIdentity(other).address == third.get() && connections.eraseIdentity(other).count == 1,
            "indexed lookup and retirement must agree");
    witness.reset();
    checkCollision();
    connections.purgeExpired([](const SessionIdentity&) { require(false, "owner is still live"); });
    require(connections.findUnique(route) && connections.bind(third, {{}, other, 0, 2259}),
            "purging the expired witness must restore uniqueness");
    auto stale = route;
    stale.connection_identity = other;
    require(!connections.findUnique(stale) && !connections.findExact(stale),
            "an unrelated identity cannot select the live owner");
    stale = route;
    stale.peer = std::shared_ptr<FixturePeer>(owner.get(), [](FixturePeer*) {});
    require(!connections.findUnique(stale), "same address with a different owner is stale");
}

void checkIngressCapacity() {
    FixtureConnections connections;
    std::vector<std::shared_ptr<FixturePeer>> live;
    const SessionIdentity owner{"distinct-peer", "shared-token"};
    for(std::size_t i = 0; i < FixtureConnections::Capacity; ++i) {
        live.push_back(std::make_shared<FixturePeer>());
        require(connections.bind(live.back(), {{}, owner, 0, 2225}).has_value(),
                "bind each tracked address up to the ingress limit");
    }
    auto spare = std::make_shared<FixturePeer>();
    require(!connections.bind(spare, {{}, owner, 0, 2225}), "reject a live record above the limit");
    live.back().reset();
    connections.purgeExpired([](SessionIdentity const&) {
        require(false, "an expired slot cannot retire a multiply bound identity");
    });
    require(connections.bind(spare, {{}, owner, 0, 2225}) == FixtureConnections::Capacity + 1,
            "reclaim an expired slot and keep the sequence monotonic");
    const auto erased = connections.eraseIdentity(owner);
    require(erased.count == FixtureConnections::Capacity && connections.clear() == 0 &&
                connections.findIdentity(owner).status == IngressIdentityStatus::Missing,
            "identity removal drains all indexed records without leaving orphans");
}

void checkExpiredP120Logins() {
    using namespace std::chrono_literals;
    using Map = SessionMap<std::string>;
    using Phase = LatestLoginState;
    using Selection = FixtureConnections::Selection;
    const Map::TimePoint start{};
    for (int protocol : kP120Protocols) {
        for (const auto phase : {Phase::AwaitingLogin, Phase::Prepared, Phase::Forwarded}) {
            FixtureConnections connections;
            Map sessions;
            const SessionIdentity old{"raknet:120", "old"}, fresh{old.ownerKey, "fresh"};
            const auto peer = std::make_shared<FixturePeer>();
            const auto first = connections.bind(peer, {{}, old, 0, protocol, phase});
            require(first && sessions.begin(old.ownerKey, protocol, old.connectionToken, start) ==
                    SessionInsertResult::Inserted, "missing pending session");
            if (phase == Phase::Forwarded)
                require(sessions.markLoginForwarded(old.ownerKey, old.connectionToken, protocol, start + 5s),
                        "forwarding must refresh the pending deadline");
            const auto expiry = start + (phase == Phase::Forwarded ? 15s : 10s);
            std::vector<Selection> queued;
            const auto sweep = [&](Map::TimePoint now) {
                connections.visitExpiredP120Logins(sessions, now, [&](auto& record, Selection route) {
                    queued.push_back(std::move(route));
                    FixtureConnections::rejectLogin(record, sessions);
                });
            };
            sweep(expiry - 1ms);
            require(queued.empty() && connections.findPeer(peer.get())->loginState == phase,
                    "valid login closed before its deadline");
            require(!sessions.lookup(old.ownerKey, expiry), "fixture must expire before the ingress sweep");
            const auto witness = std::make_shared<FixturePeer>();
            const auto collision = connections.bind(witness, {{}, old, 0, 2225});
            sweep(expiry);
            require(queued.empty() && collision && connections.eraseExact({2225, *collision, witness, old}) ==
                    IngressGenerationRemoval::IdentityRetained, "ambiguous identity scheduled a close");
            const auto replacement = std::make_shared<FixturePeer>();
            const auto next = connections.bind(replacement, {{}, fresh, 0, protocol, Phase::Forwarded});
            require(next && sessions.begin(fresh.ownerKey, protocol, fresh.connectionToken, expiry) ==
                    SessionInsertResult::Inserted && sessions.markLoginForwarded(
                        fresh.ownerKey, fresh.connectionToken, protocol, expiry) &&
                    sessions.markAuthenticated(fresh.ownerKey, fresh.connectionToken, expiry), "replacement login failed");
            connections.findPeer(replacement.get())->authenticated_player = 300;
            sweep(expiry);
            sweep(expiry + 20s);
            require(queued.size() == 1 && queued.front().sequence == *first && queued.front().peer == peer &&
                    connections.findExact(queued.front())->loginState == Phase::Closing &&
                    sessions.isAuthenticated(fresh.ownerKey, fresh.connectionToken, protocol, expiry + 20s),
                    "expired peer must close exactly once without closing its replacement");
            require(connections.eraseExact(queued.front()) == IngressGenerationRemoval::LastIdentityBinding &&
                    connections.bind(peer, {{}, old, 0, protocol, Phase::None}) &&
                    !connections.findExact(queued.front()), "late close matched a reused peer");
            const auto other = std::make_shared<FixturePeer>();
            require(connections.bind(other, {{}, {"other", "older"}, 0, 685, Phase::AwaitingLogin}).has_value(),
                    "missing 1.21 control peer");
            sweep(expiry + 30s);
            require(queued.size() == 1, "passive or 1.21 binding acquired a 1.20 timeout");
        }
    }
}

void checkExpiredIngressRetirement() {
    const SessionIdentity oldIdentity{"player", "previous"};
    const SessionIdentity newIdentity{oldIdentity.ownerKey, "replacement"};
    FixtureConnections connections;
    SessionMap<std::string> sessions;
    std::vector<SessionIdentity> retired;
    const auto sweep = [&] {
        connections.purgeExpired([&](SessionIdentity const& identity) {
            retired.push_back(identity);
            require(sessions.erase(identity.ownerKey, identity.connectionToken),
                    "the last binding must retire its authenticated session");
        });
    };
    auto peer = std::make_shared<FixturePeer>();
    auto witness = std::make_shared<FixturePeer>();
    const auto first = connections.bind(peer, {{}, oldIdentity, 0, 2168, LatestLoginState::Forwarded});
    require(first && connections.bind(witness, {{}, oldIdentity, 0, 2225}),
            "fixture needs an owned peer and a passive collision witness");
    require(sessions.begin(oldIdentity.ownerKey, 2168, oldIdentity.connectionToken) == SessionInsertResult::Inserted &&
                sessions.markAuthenticated(oldIdentity.ownerKey, oldIdentity.connectionToken),
            "fixture must have an authenticated session");
    peer.reset();
    sweep();
    require(retired.empty() && sessions.contains(oldIdentity.ownerKey) && connections.findPeer(witness.get()),
            "the live witness keeps the session after the first expiry");
    witness.reset();
    sweep();
    sweep();
    require(retired == std::vector{oldIdentity} && !sessions.contains(oldIdentity.ownerKey) &&
                connections.findIdentity(oldIdentity).status == IngressIdentityStatus::Missing,
            "expiry must retire the old identity exactly once");
    auto replacement = std::make_shared<FixturePeer>();
    const auto next = connections.bind(replacement, {{}, newIdentity, 0, 2193, LatestLoginState::Forwarded});
    require(next && *next > *first &&
                sessions.begin(newIdentity.ownerKey, 2193, newIdentity.connectionToken) == SessionInsertResult::Inserted &&
                sessions.markAuthenticated(newIdentity.ownerKey, newIdentity.connectionToken) &&
                !sessions.erase(oldIdentity.ownerKey, oldIdentity.connectionToken),
            "a fresh version and token must admit the owner and reject stale cleanup");
}

void checkLegacyMinecartIdentity() {
    using namespace packet_adapters;
    using Disposition = P2193WorldSendDisposition;
    constexpr auto start = DescribeP2193WorldPacket(11);
    constexpr auto actorData = DescribeP2193WorldPacket(39);
    constexpr std::string_view chest = "minecraft:chest_minecart";
    const SessionIdentity owner{"player", "first-token"};
    FixtureConnections connections;
    const auto peer = std::make_shared<FixturePeer>();
    const auto sequence = connections.bind(peer, {{}, owner, 0, 2193, LatestLoginState::Forwarded});
    require(sequence.has_value(), "bind a 2193 generation");
    const FixtureConnections::Selection expected{2193, *sequence, peer, owner};
    auto* record = connections.findUnique(expected);
    require(record != nullptr, "the 2193 generation is current");
    auto& world = record->p2193World;
    P2193PreparedWorldPayload payload{.announcedRuntimeId = 42};
    require(world.commit(start, true, world.select(start, true), payload) == Disposition::Forward,
            "publish StartGame before actor data");

    world.minecarts().publish(7, 12, chest);
    const auto first = world.select(actorData, true, 12);
    require(first.minecart && world.minecarts().contains(first.minecart) &&
                world.commit(actorData, true, first, payload) == Disposition::Forward &&
                !world.select(actorData, true, 99).minecart,
            "capture only the tracked minecart and commit its display block update");
    world.minecarts().remove(7);
    require(!world.minecarts().contains(first.minecart) &&
                world.commit(actorData, true, first, payload) == Disposition::Skip,
            "remove invalidates a pending update");
    world.minecarts().publish(7, 12, chest);
    const auto readded = world.select(actorData, true, 12);
    require(readded.minecart && !world.minecarts().contains(first.minecart),
            "remove and re-add with the same IDs cannot restore the old identity");

    world.minecarts().publish(7, 13, chest);
    const auto reassigned = world.select(actorData, true, 13);
    require(reassigned.minecart && !world.minecarts().contains(readded.minecart) &&
                !world.select(actorData, true, 12).minecart,
            "a reused unique ID invalidates its previous runtime");
    world.minecarts().publish(8, 13, chest);
    const auto reusedRuntime = world.select(actorData, true, 13);
    require(reusedRuntime.minecart && !world.minecarts().contains(reassigned.minecart),
            "a reused runtime ID invalidates its previous unique ID");
    std::string incomingType = "minecraft:hopper_minecart";
    world.minecarts().publish(8, 13, incomingType);
    const auto hopper = world.select(actorData, true, 13);
    incomingType.front() = 'x';
    require(hopper.minecart && hopper.minecart->display.actor_type == "minecraft:hopper_minecart" &&
                hopper.minecart->display.runtime_id == 13 && reusedRuntime.minecart->display.actor_type == chest &&
                world.commit(actorData, true, reusedRuntime, payload) == Disposition::Skip,
            "equal wire IDs cannot restore the old type, and the published type survives its source buffer");
    world.minecarts().publish(8, 13, "minecraft:horse");
    require(!world.select(actorData, true, 13).minecart &&
                world.commit(actorData, true, hopper, payload) == Disposition::Skip,
            "a validated non-minecart announcement clears a conflicting association");

    world.minecarts().publish(8, 13, chest);
    const auto oldDimension = world.select(actorData, true, 13);
    world.minecarts().clear();
    require(!world.minecarts().contains(oldDimension.minecart) &&
                world.commit(actorData, true, oldDimension, payload) == Disposition::Skip,
            "a dimension transition discards prior actor updates");
    world.minecarts().publish(8, 13, chest);
    const auto oldConnection = world.select(actorData, true, 13);
    require(connections.eraseExact(expected) == IngressGenerationRemoval::LastIdentityBinding,
            "retire the original 2193 connection");
    const auto next = connections.bind(peer, {{}, owner, 0, 2193, LatestLoginState::Forwarded});
    require(next && !connections.findUnique(expected), "the old captured connection cannot be committed");
    auto* replacement = connections.findUnique({2193, *next, peer, owner});
    require(replacement != nullptr, "find the replacement generation");
    replacement->p2193World.minecarts().publish(8, 13, chest);
    require(!replacement->p2193World.minecarts().contains(oldConnection.minecart),
            "even the same pair of actor IDs on the new connection cannot reuse the old snapshot");
}

} // namespace

void runConnectionProtocolRoutesTests() {
    checkMixedNativeLanePolicy();
    checkP120Bootstrap();
    checkP120InitialLoading();
    checkConcurrentRoutePairs();
    checkSpawnedPlayerBinding();
    checkNativeBroadcastRecipients();
    for (const int protocol : kRakProtocols)
        for (const int replacement : kRakProtocols)
            checkMixedNativeLaneOwnership(protocol, replacement);
    checkIngressOwnership();
    checkPairedIdentityLookup();
    checkIngressCapacity();
    checkExpiredIngressRetirement();
    checkExpiredP120Logins();
    checkLegacyMinecartIdentity();
    using Insert = ProtocolRouteInsertResult;
    using State  = ProtocolRouteState;

    ConnectionProtocolRoutes routes;
    require(routes.bind("owner", "original", 1001) == Insert::Inserted, "initial route did not bind");
    auto awaiting = routes.lookup("owner", "original");
    require(awaiting && awaiting->protocol == 1001 && awaiting->state == State::AwaitingLogin,
            "bound route lost its negotiated protocol or initial state");

    require(!routes.prepareLogin("owner", "other", 1001), "foreign token prepared login");
    require(!routes.prepareLogin("owner", "original", 2225), "different protocol prepared login");
    require(!routes.activate("owner", "other", 1001), "foreign token activated routing");
    require(!routes.activate("owner", "original", 2225), "different protocol activated routing");
    require(routes.prepareLogin("owner", "original", 1001), "valid login preparation failed");
    auto prepared = routes.lookup("owner", "original");
    require(prepared && prepared->protocol == 1001 && prepared->state == State::LoginPrepared,
            "login preparation did not advance the route");
    require(!routes.prepareLogin("owner", "original", 1001), "prepared route accepted a second login");
    require(!routes.activate("owner", "original", 2225), "prepared route activated for a different protocol");
    require(routes.activate("owner", "original", 1001), "prepared route did not activate");
    auto active = routes.lookup("owner", "original");
    require(active && active->protocol == 1001 && active->state == State::Routing,
            "routing lost the negotiated protocol or active state");
    require(!routes.activate("owner", "original", 1001), "active route accepted a second activation");

    require(routes.markClosing("owner", "original"), "route did not enter closing");
    auto closing = routes.lookup("owner", "original");
    require(closing && closing->state == State::Closing, "closing phase was not retained");
    require(!routes.prepareLogin("owner", "original", 1001)
                && !routes.activate("owner", "original", 1001),
            "closing route became usable again");
    require(routes.erase("owner", "original") && routes.empty(), "close did not release the route");

    require(routes.bind("owner", "replacement", 2225) == Insert::Inserted, "owner could not bind a new route");
    require(!routes.lookup("owner", "original") && !routes.markClosing("owner", "original")
                && !routes.erase("owner", "original") && !routes.activate("owner", "original", 2225),
            "stale connection affected the replacement route");
    require(routes.activate("owner", "replacement", 2225), "replacement could not activate directly");
    auto replacement = routes.lookup("owner", "replacement");
    require(replacement && replacement->protocol == 2225 && replacement->state == State::Routing,
            "replacement route inherited stale metadata");

    require(routes.bind("next-owner", "next-token", 1001) == Insert::Inserted, "second owner could not bind");
    routes.clear();
    require(routes.empty() && !routes.lookup("owner", "replacement") && !routes.lookup("next-owner", "next-token"),
            "route reset left old connection metadata");
    require(routes.bind("owner", "after-reset", 2225) == Insert::Inserted, "reset did not release the owner");
}

} // namespace magicstar::tests
