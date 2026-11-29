#include "MagicStar/PacketAdapters/Common/PacketWire.h"
#include "MagicStar/PacketAdapters/Common/StartGameSnapshot.h"
#include "MagicStar/PacketAdapters/Common/NetworkNbtReader.h"
#include "MagicStar/PacketAdapters/P2168/P2168BlockActorData.h"

#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>

namespace magicstar::tests {
namespace {

using packet_adapters::detail::ReadNetworkNbtCompound;
using packet_adapters::detail::StartGameCursor;
using packet_adapters::wire::readVarUInt;

void require(bool condition, char const* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void requireRejectedVar32(std::string_view bytes, std::size_t consumed, std::uint32_t cursorValue = 0) {
    std::size_t offset = 0;
    require(!readVarUInt<std::uint32_t>(bytes, offset) && offset == consumed,
            "wire VarUInt32 accepted malformed data or consumed the wrong span");

    StartGameCursor cursor(bytes);
    require(cursor.var32() == cursorValue, "invalid VarUInt32 changed the cursor value");
    require(!cursor.valid() && !cursor.finished() && cursor.offset() == consumed,
            "cursor VarUInt32 did not stop at the malformed byte");
    (void)cursor.byte();
    cursor.skip(1);
    require(!cursor.valid() && cursor.offset() == consumed, "failed cursor consumed additional data");
}

std::string nestedCompound(unsigned children) {
    std::string compound("\x0a\x00", 2);
    for (unsigned index = 0; index < children; ++index) {
        compound.append("\x0a\x00", 2);
    }
    compound.append(children + 1, '\0');
    return compound;
}

} // namespace

void runProtocolPrimitivesTests() {
    constexpr std::string_view maxVar32("\xff\xff\xff\xff\x0f\x7f", 6);
    std::size_t offset = 0;
    require(readVarUInt<std::uint32_t>(maxVar32, offset) == std::numeric_limits<std::uint32_t>::max()
                && offset == 5,
            "wire VarUInt32 lost the full-width value or consumed the next field");
    require(readVarUInt<std::uint32_t>(maxVar32, offset) == 127 && offset == maxVar32.size(),
            "wire VarUInt32 ignored the incoming offset");

    StartGameCursor varCursor(maxVar32);
    require(varCursor.var32() == std::numeric_limits<std::uint32_t>::max() && varCursor.offset() == 5,
            "cursor VarUInt32 lost the full-width value or consumed the next field");
    require(varCursor.var32() == 127 && varCursor.finished(), "cursor did not finish at the end of a VarUInt32");

    requireRejectedVar32(std::string_view("\x81\x00\x01", 3), 2, 1); // Nonminimal 1
    requireRejectedVar32(std::string_view("\x80\x80\x80\x80\x10\x01", 6), 5); // Width overflow
    requireRejectedVar32(std::string_view("\x80", 1), 1); // Truncated
    requireRejectedVar32(std::string_view("\x80\x80\x80\x80\x80\x01", 6), 5); // Unterminated at width limit

    constexpr std::string_view maxVar64("\xff\xff\xff\xff\xff\xff\xff\xff\xff\x01", 10);
    offset = 0;
    require(readVarUInt<std::uint64_t>(maxVar64, offset) == std::numeric_limits<std::uint64_t>::max()
                && offset == maxVar64.size(),
            "wire VarUInt64 lost the full-width value");
    StartGameCursor var64Cursor(maxVar64);
    var64Cursor.var64();
    require(var64Cursor.finished(), "cursor rejected the full-width VarUInt64");

    constexpr std::string_view redundantSigned64("\x81\x81\x00\x01", 4);
    StartGameCursor signedCursor(redundantSigned64);
    require(signedCursor.signed64() == -65 && !signedCursor.valid() && signedCursor.offset() == 3,
            "nonminimal signed VarInt64 changed the cursor's accumulated value or consumed the next field");
    require(signedCursor.var64() == 0 && signedCursor.offset() == 3,
            "failed VarInt64 cursor consumed another field");

    packet_adapters::detail::StartGameWriter writer;
    writer.varUInt32(std::numeric_limits<std::uint32_t>::max());
    writer.varUInt64(std::numeric_limits<std::uint64_t>::max());
    require(writer.bytes == std::string(maxVar32.substr(0, 5)).append(maxVar64),
            "StartGame writer changed a maximum-width VarUInt encoding");

    StartGameCursor stringCursor(std::string_view("\x02\x7f", 2));
    stringCursor.string();
    require(!stringCursor.valid() && stringCursor.offset() == 1,
            "truncated string consumed part of its payload");
    (void)stringCursor.byte();
    require(!stringCursor.valid() && !stringCursor.finished() && stringCursor.offset() == 1,
            "failed string cursor advanced when read again");

    auto withinDepth = nestedCompound(63);
    StartGameCursor withinDepthCursor(withinDepth);
    require(ReadNetworkNbtCompound(withinDepthCursor) && withinDepthCursor.finished(),
            "network NBT rejected the deepest allowed compound");
    auto beyondDepth = nestedCompound(64);
    StartGameCursor beyondDepthCursor(beyondDepth);
    require(!ReadNetworkNbtCompound(beyondDepthCursor) && beyondDepthCursor.offset() == 2 + 64 * 2,
            "network NBT did not stop before parsing a compound beyond the depth budget");

    constexpr std::string_view nonfiniteCompound("\x0a\x00\x05\x00\x00\x00\x80\x7f\x00", 9);
    std::string blockActorData(3, '\0');
    blockActorData.append(nonfiniteCompound);
    require(!packet_adapters::ValidateP2168BlockActorData(blockActorData),
            "block actor data accepted a nonfinite NBT float");
    blockActorData[10] = '\x3f';
    require(packet_adapters::ValidateP2168BlockActorData(blockActorData),
            "block actor data rejected a finite NBT float");

    // The p975 StartGame converter skips floating NBT payloads as opaque bytes.
    StartGameCursor legacyCursor(nonfiniteCompound);
    packet_adapters::detail::ReadLegacyNetworkNbtCompound(legacyCursor);
    require(legacyCursor.finished(), "legacy StartGame NBT rejected an opaque float payload");
}

} // namespace magicstar::tests
