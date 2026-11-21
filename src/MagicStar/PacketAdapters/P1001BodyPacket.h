#pragma once

#include "mc/deps/core/utility/BinaryStream.h"
#include "mc/network/Packet.h"

#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace magicstar::packet_adapters {

class P1001BodyPacket final : public ::Packet {
public:
    P1001BodyPacket(::Packet const& canonicalPacket, std::string body)
    : Packet(canonicalPacket), mId(canonicalPacket.getId()), mName(canonicalPacket.getName()), mBody(std::move(body)) {}

    MinecraftPacketIds getId() const override { return mId; }
    std::string_view getName() const override { return mName; }
    std::string_view body() const noexcept { return mBody; }
    void write(BinaryStream& stream) const override { stream.mBuffer.append(mBody); }
    void write(BinaryStream& stream, cereal::ReflectionCtx const&) const override { write(stream); }
    void writeWithSerializationMode(
        BinaryStream& stream,
        cereal::ReflectionCtx const&,
        std::optional<SerializationMode>
    ) const override { write(stream); }
    SerializationMode getSerializationMode() const override { return SerializationMode::ManualOnly; }
    Bedrock::Result<void> _read(ReadOnlyBinaryStream&) override {
        return nonstd::make_unexpected(Bedrock::ErrorInfo{std::make_error_code(std::errc::operation_not_supported)});
    }

private:
    MinecraftPacketIds const mId;
    std::string const mName;
    std::string const mBody;
};

} // namespace magicstar::packet_adapters
