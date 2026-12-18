#include "MagicStar/PacketAdapters/P2259/P2259BlockItems.h"
#include "MagicStar/PacketAdapters/P2259/P2259Routes.h"

#include <stdexcept>
#include <string>
#include <string_view>

namespace magicstar::tests {
namespace {
using namespace packet_adapters;
using namespace std::string_view_literals;

std::string item(std::uint32_t block) {
    // Negative item ID, count, metadata, a present signed stack ID and opaque extra data.
    std::string bytes("\xe7\xff\x0b\0\x80\2\1\x81\1"sv);
    wire::appendVarUInt32(bytes, block);
    bytes.append("\5\0\x90\xa6\xe2\x3e"sv);
    return bytes;
}

std::string frame(PacketId id, std::uint32_t block) {
    const auto stack = item(block);
    const std::string empty(kEmptyNetworkItem);
    const std::string name("\x42\1\xff\0\1\2"sv);
    switch (id) {
    case 31: return std::string("\x88\1"sv) + stack + "\x02\x03\x77";
    case 32: return std::string("\x88\1"sv) + stack + empty + item(0) + empty + stack;
    case 49: return std::string("\xff\xff\xff\xff\x0f\3"sv) + stack + empty + item(0) + name + stack;
    case 50: return std::string("\xf0\x85\1\1"sv) + name + '\1' + stack + stack;
    default: throw std::runtime_error("invalid test packet");
    }
}

std::string eventBody(std::uint32_t event, std::uint32_t bits) {
    std::string body;
    wire::appendVarUInt32(body, event * 2);
    body.append("\0\0\x80\xbf\0\0\x80\x3f\0\0\0\0"sv);
    wire::appendVarUInt32(body, (bits & 0x80000000U) ? ~(bits * 2) : bits * 2);
    return body;
}

std::string blockSound(std::string_view name, std::uint32_t bits) {
    std::string bytes;
    wire::appendVarUInt32(bytes, static_cast<std::uint32_t>(name.size()));
    bytes.append(name).append(12, '\0');
    wire::appendVarUInt32(bytes, (bits & 0x80000000U) ? ~(bits * 2) : bits * 2);
    bytes.append("\3abc\0\1\1\2\3\4\5\6\7\10\1"sv).append(12, '\0');
    return bytes;
}

void expectProjected(PacketId id, std::string_view body, std::string_view expected, std::uint64_t recipient = 0) {
    std::string output = "keep";
    if (!p2259::HandlesBlockItems(id) || !p2259::ProjectBlockItems(id, body, output, recipient) || output != expected)
        throw std::runtime_error("incorrect 2259 block projection for packet " + std::to_string(id));
}

void expectRejected(PacketId id, std::string_view body, std::uint64_t recipient = 0) {
    std::string output = "keep";
    if (p2259::ProjectBlockItems(id, body, output, recipient) || output != "keep")
        throw std::runtime_error("unexpected 2259 projection or partial write for packet " + std::to_string(id));
}

void checkBoundaries(PacketId id, const std::string& body, std::uint64_t recipient = 0) {
    for (std::size_t n = 0; n < body.size(); ++n) expectRejected(id, std::string_view(body).substr(0, n), recipient);
    expectRejected(id, body + '\0', recipient);
}

void checkRemoteEquipment() {
    constexpr auto discPress = 0x1afbb42cU;
    constexpr std::uint64_t observer = 42;
    const std::string actor("\x88\1"sv); // Runtime ID 136.
    const std::string empty(kEmptyNetworkItem);
    for (PacketId id : {31, 32}) {
        const auto visible = frame(id, 0x5fb247a6U);
        const auto hidden = frame(id, discPress);
        const auto cleared = id == 31 ? actor + empty + "\2\3\x77" : actor + empty + empty + item(0) + empty + empty;
        expectProjected(id, visible, visible, observer);
        expectProjected(id, hidden, cleared, observer);
        expectProjected(id, visible, visible, observer);
        checkBoundaries(id, hidden, observer);
        expectRejected(id, hidden, 136);
        expectRejected(id, hidden, 0);
        expectRejected(id, '\0' + hidden.substr(actor.size()), observer);
        expectRejected(id, frame(id, 0xffffffffU), observer);
        auto invalid = hidden;
        invalid[actor.size() + 6] = 2; // Invalid stack ID presence byte.
        expectRejected(id, invalid, observer);
        invalid = hidden;
        invalid[actor.size()] = invalid[actor.size() + 1] = 0;
        expectRejected(id, invalid, observer);
        invalid = hidden;
        invalid[actor.size() + 2] = invalid[actor.size() + 3] = 0;
        expectRejected(id, invalid, observer);
    }
    const auto neighbors = item(0x5fb247a6U) + empty + item(0);
    expectProjected(32, actor + item(0x07d89310U) + item(discPress) + neighbors,
                     actor + item(0x53073692U) + empty + neighbors, observer);
    for (PacketId id : {49, 50}) expectRejected(id, frame(id, discPress), observer);
    std::string output = "keep";
    if (p2259::ProjectHeldSelection(frame(31, discPress), 136, output) || output != "keep")
        throw std::runtime_error("2259 observer fallback accepted an authoritative selection");
}
} // namespace

void runP2259BlockItemsTests() {
    checkRemoteEquipment();
    constexpr auto changed = 0x07d89310U;
    constexpr auto jukebox = 0x5fb247a6U;
    constexpr auto unknown = 0xffffffffU;
    constexpr PacketId packets[]{31, 32, 49, 50};
    unsigned replacements = 0;
    unsigned aliases = 0;
    for (const auto& row : detail::kP2259TerrainReplacements) {
        const bool disc = row.source == 0x1afbb42cU || row.source == 0x3c5b1c4eU ||
                          row.source == 0x9a9725e7U || row.source == 0xa3104205U;
        if (disc) ++aliases;
        else ++replacements;
        std::string original;
        for (auto name : {"place", "step", "item.use.on", "hit", "break"}) {
            const auto sound = blockSound(name, row.source);
            const auto target = blockSound(name, row.target);
            if (disc) expectRejected(123, sound);
            else expectProjected(123, sound, target);
            if (p2259::ProjectRequest(123, target, original) != p2259::Ingress::Projected ||
                original != (disc ? target : sound))
                throw std::runtime_error("2259 sound mapped a terrain alias or lost its optional fields");
        }
        if (!p2259::ProjectHeldSelection(frame(31, row.target), 136, original) ||
            original != frame(31, disc ? jukebox : row.source))
            throw std::runtime_error("held selection did not resolve to the original 2225 state");
        for (auto id : packets) {
            if (disc) expectRejected(id, frame(id, row.source));
            else expectProjected(id, frame(id, row.source), frame(id, row.target));
        }
        for (auto event : {2001U, 2021U}) {
            if (disc) expectRejected(25, eventBody(event, row.source));
            else expectProjected(25, eventBody(event, row.source), eventBody(event, row.target));
        }
    }
    if (replacements != 48 || aliases != 4) throw std::runtime_error("2259 palette coverage changed");
    unsigned shared = 0;
    for (const auto& row : detail::kP2225BlockProjectionRows) {
        if (FindBlockProjectionRow(detail::kP2259TerrainReplacements, row.source)) continue;
        if (p2259::ProjectExactBlock(row.source) != row.source || p2259::ResolveNativeBlock(row.source) != row.source)
            throw std::runtime_error("2259 shared block changed");
        ++shared;
    }
    if (shared != 23908) throw std::runtime_error("2259 shared palette coverage changed");
    const auto selection = frame(31, jukebox);
    std::string output = "keep";
    for (std::size_t end = 0; end < selection.size(); ++end)
        if (p2259::ProjectHeldSelection(std::string_view(selection).substr(0, end), 136, output) || output != "keep")
            throw std::runtime_error("truncated 2259 selection");
    if (p2259::ProjectHeldSelection(selection, 0, output) || p2259::ProjectHeldSelection(selection, 137, output) ||
        p2259::ProjectHeldSelection(selection + '\0', 136, output) ||
        p2259::ProjectHeldSelection(frame(31, unknown), 136, output) ||
        p2259::ProjectHeldSelection(frame(31, changed), 136, output) || output != "keep")
        throw std::runtime_error("invalid or unbound 2259 selection");

    for (auto id : packets) {
        checkBoundaries(id, frame(id, changed));
        expectRejected(id, frame(id, unknown));
        for (auto block : {0U, jukebox}) {
            const auto body = frame(id, block);
            expectProjected(id, body, body);
        }
    }
    checkBoundaries(25, eventBody(2001, changed));
    checkBoundaries(123, blockSound("place", changed));
    for (const auto& body : {blockSound("step", 0), blockSound("hit", 0xffffffffU),
                             blockSound("splash", changed), blockSound("jump", changed)})
        expectProjected(123, body, body);
    auto invalidSound = blockSound("step", changed);
    invalidSound.pop_back();
    std::string soundOutput = "keep";
    if (p2259::ProjectRequest(123, invalidSound, soundOutput) != p2259::Ingress::Discard ||
        soundOutput != "keep") throw std::runtime_error("partial 2259 sound accepted");
    expectRejected(25, eventBody(2021, unknown));
    auto nonfinite = eventBody(2001, changed);
    nonfinite[5] = '\x7f';
    expectRejected(25, nonfinite);
    for (auto event : {2000U, 2029U, 3600U}) {
        const auto body = eventBody(event, changed);
        expectProjected(25, body, body);
    }
    static_assert(!p2259::HandlesBlockItems(30) && !p2259::HandlesBlockItems(148));
    expectRejected(30, frame(31, changed));
    expectRejected(49, "\0\xff\xff\xff\xff\x0f"sv);
    for (char container = 67; container <= 70; ++container) {
        const std::string content{0, 0, container, 0};
        const std::string slot{0, 0, 1, container, 0, 0};
        expectProjected(49, content + item(changed), content + item(0x53073692U));
        expectProjected(50, slot + item(changed), slot + item(0x53073692U));
        expectRejected(49, content + item(0x1afbb42cU));
        expectRejected(50, slot + item(0x1afbb42cU));
    }
    expectRejected(49, std::string("\0\0\x47\0"sv) + item(changed));
    expectRejected(50, std::string("\0\0\1\x47\0\0"sv) + item(changed));
    expectRejected(50, std::string("\0\0\2\0"sv) + item(changed));
    expectRejected(50, "\0\0\0\0\1\0\1\0\0\0\x80\0\0"sv);
    expectRejected(50, "\0\0\0\0\1\0\1\0\0\0\xff\xff\xff\xff\x10\0"sv);
    expectRejected(50, std::string("\0\0\0\1"sv) + item(changed) + item(unknown));
    expectRejected(49, std::string("\0\1"sv) + item(changed) + std::string("\1\0"sv) + item(0x1afbb42cU));
    auto slot = std::string("\0\0\0\0"sv) + item(changed);
    if (!p2259::ProjectBlockItems(50, slot, slot) || slot != std::string("\0\0\0\0"sv) + item(0x53073692U))
        throw std::runtime_error("2259 slot without storage failed in place");

    // This source hash grows by one byte. Both input and output must fit the budget.
    const auto held = [](std::uint32_t block, std::size_t size) {
        std::string body("\1\1\0\1\0\0\0"sv);
        wire::appendVarUInt32(body, block);
        const auto length = size - body.size() - 4 - 3;
        wire::appendVarUInt32(body, static_cast<std::uint32_t>(length));
        body.append(length, '\0').append("\1\2\3"sv);
        if (body.size() != size) throw std::runtime_error("bad budget fixture");
        return body;
    };
    expectProjected(31, held(changed, kP2225InventoryBodyBudget - 1), held(0x53073692U, kP2225InventoryBodyBudget));
    expectRejected(31, held(changed, kP2225InventoryBodyBudget));
    expectRejected(31, held(0, kP2225InventoryBodyBudget + 1));
}

} // namespace magicstar::tests
