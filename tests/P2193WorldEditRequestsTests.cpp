#include "MagicStar/PacketAdapters/P2168/P2168PlayerRequests.h"

#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>

namespace magicstar::tests {
namespace {

struct Fixture {
    std::uint32_t id;
    std::string_view name;
    std::string_view hex;
};

// Native 2225 world-editor and locked-map specimens, plus the five BookEdit
// fixtures cross-read by the native UI probe. The 2193 StructureEditorData
// schema uses the same optional RedactableString as the native 90 specimens.
constexpr Fixture kRequests[] = {
    {78, "entity-absent",
     "00ef9bafcdf8acd1918101097361792070726f6265066f7574707574084f524947494e414c00"
     "01b29e43ff01"},
    {78, "entity-present-text",
     "00ef9bafcdf8acd1918101097361792070726f6265066f7574707574084f524947494e414c04"
     "5341464501b29e43ff01"},
    {78, "block-absent",
     "01810281018208000001097361792070726f6265066f7574707574084f524947494e414c0001"
     "b29e43ff01"},
    {78, "block-present-empty",
     "01810281018208010101097361792070726f6265066f7574707574084f524947494e414c0001"
     "b29e43ff01"},
    {78, "block-present-text",
     "01810281018208020001097361792070726f6265066f7574707574084f524947494e414c0453"
     "41464501b29e43ff01"},
    {90, "name-absent",
     "810281018208084f524947494e414c0004646174610101020764656661756c740000000a2a86"
     "018102810182089593d89fee470000000000a03f0000403fb45372910000a0bf0000003f0000"
     "4040000100"},
    {90, "name-present-empty",
     "810281018208084f524947494e414c010004646174610001040770616c657474650100000a2a"
     "86018102810182089593d89fee470101010000a03f0000403fb45372910000a0bf0000003f00"
     "004040000100"},
    {90, "name-present-text",
     "810281018208084f524947494e414c01045341464504646174610101060764656661756c7400"
     "01000a2a86018102810182089593d89fee470202020000a03f0000403fb45372910000a0bf00"
     "00003f00004040000100"},
    {97, "book-0",
     "0e00040b5061676520e6b58be8af950570686f746f"},
    {97, "book-1",
     "0e01040b5061676520e6b58be8af950570686f746f"},
    {97, "book-2",
     "0e0204"},
    {97, "book-3",
     "0e030406"},
    {97, "book-4",
     "0e0404426f6f6b06417574686f72053132333435"},
    {98, "request-0",
     "000000000b70726f62652e7363656e65"},
    {98, "request-1",
     "7f01025b5d2a00"},
    {98, "request-2",
     "80010200540b70726f62652e7363656e65"},
    {98, "request-3",
     "ff7f03025b5d7e00"},
    {98, "request-4",
     "8080010400a80b70726f62652e7363656e65"},
    {98, "request-5",
     "ef9bafcdf8acd191810105025b5dd200"},
    {98, "request-6",
     "ffffffffffffffffff010600fc0b70726f62652e7363656e65"},
    {125, "page-0",
     "00ff810281018208"},
    {125, "page-255",
     "ff008102fe078208"},
    {131, "typed-map-copy--123456789-0",
     "a9b4de7500"},
    {131, "typed-map-copy-0-129",
     "008202"},
    {131, "typed-map-copy-128--4886718345",
     "8002919eabb424"},
    {132, "operation-0",
     "008102810182080764656661756c740000000a2a86018102810182089593d89fee4700000000"
     "00a03f0000403fb45372910000a0bf0000003f0000404000"},
    {132, "operation-1",
     "0e70726f62653a74656d706c6174658102810182080770616c657474650100000a2a86018102"
     "810182089593d89fee470101010000a03f0000403fb45372910000a0bf0000003f0000404001"},
    {132, "operation-2",
     "008102810182080764656661756c740001000a2a86018102810182089593d89fee4702020200"
     "00a03f0000403fb45372910000a0bf0000003f0000404002"},
    {132, "operation-3",
     "0e70726f62653a74656d706c6174658102810182080770616c657474650100010a2a86018102"
     "810182089593d89fee470303000000a03f0000403fb45372910000a0bf0000003f0000404003"},
};

std::string decodeHex(std::string_view hex) {
    const auto digit = [](char value) {
        return value >= 'a' ? value - 'a' + 10 : value - '0';
    };
    std::string body;
    body.reserve(hex.size() / 2);
    for (std::size_t offset = 0; offset < hex.size(); offset += 2) {
        body.push_back(static_cast<char>(digit(hex[offset]) * 16 + digit(hex[offset + 1])));
    }
    return body;
}

void require(bool condition, const char* message, const Fixture& fixture) {
    if (!condition) {
        throw std::runtime_error(std::string(message) + " for packet " +
                                 std::to_string(fixture.id) + " " + std::string(fixture.name));
    }
}

} // namespace

void runP2193WorldEditRequestsTests() {
    using packet_adapters::ValidateP2168PlayerRequest;
    constexpr std::uint64_t kPlayerRuntimeId = 42;
    for (const auto& fixture : kRequests) {
        const auto body = decodeHex(fixture.hex);
        require(ValidateP2168PlayerRequest(fixture.id, body, kPlayerRuntimeId),
                "world edit request must pass", fixture);
        for (std::size_t size = 0; size < body.size(); ++size) {
            require(!ValidateP2168PlayerRequest(
                        fixture.id, std::string_view(body).substr(0, size), kPlayerRuntimeId),
                    "truncated world edit request must fail", fixture);
        }
        require(!ValidateP2168PlayerRequest(fixture.id, body + '\0', kPlayerRuntimeId),
                "world edit request with trailing data must fail", fixture);
    }

    for (const auto& fixture : kRequests) {
        if (fixture.id == 90 && fixture.name == "name-present-text") {
            auto body = decodeHex(fixture.hex);
            // A length-prefixed legacy filtered name cannot stand in for the
            // presence flag in StructureEditorData.
            body.erase(15, 1);
            require(!ValidateP2168PlayerRequest(fixture.id, body, kPlayerRuntimeId),
                    "legacy filtered structure name must fail", fixture);
        }
        if (fixture.id == 132 && fixture.name == "operation-3") {
            auto body = decodeHex(fixture.hex);
            body.back() = char{4};
            require(!ValidateP2168PlayerRequest(fixture.id, body, kPlayerRuntimeId),
                    "unknown structure operation must fail", fixture);
        }
    }
}

} // namespace magicstar::tests
