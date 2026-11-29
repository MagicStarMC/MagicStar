#include "MagicStar/PacketAdapters/Common/AdapterContract.h"

#include <array>
#include <stdexcept>
#include <type_traits>

namespace magicstar::tests {

namespace {

using namespace packet_adapters;

constexpr AdapterKey c2s944(PacketId packetId) {
    return {PacketDirection::ClientToServer, {944, 975}, packetId};
}

constexpr AdapterKey c2s1001(PacketId packetId) {
    return {PacketDirection::ClientToServer, {1001, 975}, packetId};
}

constexpr AdapterKey s2c944(PacketId packetId) {
    return {PacketDirection::ServerToClient, {975, 944}, packetId};
}

constexpr AdapterKey s2c1001(PacketId packetId) {
    return {PacketDirection::ServerToClient, {975, 1001}, packetId};
}

constexpr AdapterContract contract(
    AdapterKey key,
    ConversionResult result,
    PacketCriticality criticality = PacketCriticality::NonCritical
) {
    return {key, result, criticality};
}

void require(bool condition, char const* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

constexpr std::array resultContracts{
    contract(c2s944(1), ConversionResult::Exact, PacketCriticality::Critical),
    contract(c2s1001(2), ConversionResult::Lossy),
    contract(s2c944(3), ConversionResult::Drop),
    contract(s2c1001(4), ConversionResult::Unsupported),
};
constexpr AdapterRegistry resultRegistry{resultContracts};

static_assert(ProtocolPair{944, 975} == ProtocolPair{944, 975});
static_assert(c2s944(1) == c2s944(1));
static_assert(
    contract(c2s944(1), ConversionResult::Exact, PacketCriticality::Critical)
    == contract(c2s944(1), ConversionResult::Exact, PacketCriticality::Critical)
);
static_assert(resultRegistry.valid());
static_assert(resultRegistry.resolve(c2s944(1)) == ConversionResult::Exact);
static_assert(resultRegistry.resolve(c2s1001(2)) == ConversionResult::Lossy);
static_assert(resultRegistry.resolve(s2c944(3)) == ConversionResult::Drop);
static_assert(resultRegistry.resolve(s2c1001(4)) == ConversionResult::Unsupported);
static_assert(resultRegistry.resolve(c2s944(99)) == ConversionResult::Unsupported);

constexpr std::array duplicateContracts{
    contract(c2s944(1), ConversionResult::Exact),
    contract(c2s944(1), ConversionResult::Unsupported),
};
constexpr AdapterRegistry duplicateRegistry{duplicateContracts};
static_assert(!duplicateRegistry.valid());
static_assert(duplicateRegistry.resolve(c2s944(1)) == ConversionResult::Unsupported);

constexpr std::array invalidDirectionContracts{
    contract({static_cast<PacketDirection>(-1), {944, 975}, 1}, ConversionResult::Exact),
};
constexpr AdapterRegistry invalidDirectionRegistry{invalidDirectionContracts};
static_assert(!invalidDirectionRegistry.valid());

constexpr std::array invalidResultContracts{
    contract(c2s944(1), static_cast<ConversionResult>(-1)),
};
constexpr AdapterRegistry invalidResultRegistry{invalidResultContracts};
static_assert(!invalidResultRegistry.valid());

constexpr std::array invalidCriticalityContracts{
    contract(c2s944(1), ConversionResult::Exact, static_cast<PacketCriticality>(-1)),
};
constexpr AdapterRegistry invalidCriticalityRegistry{invalidCriticalityContracts};
static_assert(!invalidCriticalityRegistry.valid());

constexpr std::array illegalPairContracts{
    contract({PacketDirection::ClientToServer, {975, 944}, 1}, ConversionResult::Exact),
};
constexpr AdapterRegistry illegalPairRegistry{illegalPairContracts};
static_assert(!illegalPairRegistry.valid());

constexpr std::array partlyInvalidContracts{
    contract(c2s944(7), ConversionResult::Exact),
    contract({PacketDirection::ClientToServer, {975, 944}, 8}, ConversionResult::Exact),
};
constexpr AdapterRegistry partlyInvalidRegistry{partlyInvalidContracts};
static_assert(!partlyInvalidRegistry.valid());
static_assert(partlyInvalidRegistry.resolve(c2s944(7)) == ConversionResult::Unsupported);

constexpr std::array criticalLossyContracts{
    contract(c2s944(1), ConversionResult::Lossy, PacketCriticality::Critical),
};
constexpr AdapterRegistry criticalLossyRegistry{criticalLossyContracts};
static_assert(!criticalLossyRegistry.valid());

constexpr std::array criticalDropContracts{
    contract(s2c944(1), ConversionResult::Drop, PacketCriticality::Critical),
};
constexpr AdapterRegistry criticalDropRegistry{criticalDropContracts};
static_assert(!criticalDropRegistry.valid());

static_assert(kAdapterRegistry.valid());
static_assert(kAdapterRegistry.resolve(c2s944(1)) == ConversionResult::Unsupported);
static_assert(!std::is_constructible_v<AdapterRegistry, std::array<AdapterContract, 1>&&>);

} // namespace

void runAdapterContractTests() {
    require(resultRegistry.valid(), "valid adapter contracts were rejected");
    require(resultRegistry.resolve(c2s944(1)) == ConversionResult::Exact, "exact contract did not resolve");
    require(resultRegistry.resolve(c2s1001(2)) == ConversionResult::Lossy, "lossy contract did not resolve");
    require(resultRegistry.resolve(s2c944(3)) == ConversionResult::Drop, "drop contract did not resolve");
    require(
        resultRegistry.resolve(s2c1001(4)) == ConversionResult::Unsupported,
        "explicit unsupported contract did not resolve"
    );
    require(resultRegistry.resolve(c2s944(99)) == ConversionResult::Unsupported, "missing key did not fail closed");

    require(
        resultRegistry.resolve({PacketDirection::ClientToServer, {975, 944}, 1})
            == ConversionResult::Unsupported,
        "reversed client-to-server pair did not fail closed"
    );
    require(
        resultRegistry.resolve({PacketDirection::ServerToClient, {944, 975}, 1})
            == ConversionResult::Unsupported,
        "reversed server-to-client pair did not fail closed"
    );
    require(
        resultRegistry.resolve({PacketDirection::ClientToServer, {766, 975}, 1})
            == ConversionResult::Unsupported,
        "p766 pair did not fail closed"
    );
    require(
        resultRegistry.resolve({PacketDirection::ServerToClient, {975, 1234}, 1})
            == ConversionResult::Unsupported,
        "unknown protocol pair did not fail closed"
    );
    require(
        resultRegistry.resolve({PacketDirection::ClientToServer, {975, 975}, 1})
            == ConversionResult::Unsupported,
        "canonical passthrough pair did not fail closed"
    );

    require(kAdapterContracts.empty(), "production adapter table is not empty");
    require(kAdapterRegistry.valid(), "empty production adapter registry is invalid");
    require(
        kAdapterRegistry.resolve(s2c1001(4)) == ConversionResult::Unsupported,
        "empty production adapter registry did not fail closed"
    );
    require(!duplicateRegistry.valid(), "duplicate adapter key was accepted");
    require(!invalidDirectionRegistry.valid(), "invalid direction was accepted");
    require(!invalidResultRegistry.valid(), "invalid conversion result was accepted");
    require(!invalidCriticalityRegistry.valid(), "invalid criticality was accepted");
    require(!illegalPairRegistry.valid(), "illegal protocol pair was accepted");
    require(
        partlyInvalidRegistry.resolve(c2s944(7)) == ConversionResult::Unsupported,
        "invalid table resolved its otherwise valid contract"
    );
    require(!criticalLossyRegistry.valid(), "critical lossy contract was accepted");
    require(!criticalDropRegistry.valid(), "critical drop contract was accepted");
    require(
        duplicateRegistry.resolve(c2s944(1)) == ConversionResult::Unsupported,
        "invalid table resolved an otherwise valid key"
    );
}

} // namespace magicstar::tests
