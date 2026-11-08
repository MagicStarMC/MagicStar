#pragma once

#include "mc/deps/core/utility/BinaryStream.h"
#include "mc/network/Packet.h"

#include <string>
#include <system_error>
#include <utility>

namespace magicstar::packet_adapters {

class P1001StartGamePacket final : public ::Packet {
public:
    P1001StartGamePacket(::Packet const& canonicalPacket, std::string body)
    : Packet(canonicalPacket), mBody(std::move(body)) {}

    MinecraftPacketIds getId() const override { return MinecraftPacketIds::StartGame; }
    std::string_view getName() const override { return "StartGamePacket"; }

    void write(BinaryStream& stream) const override { stream.mBuffer.append(mBody); }

    // Override every entry point so native reflection settings cannot restore the canonical body.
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
    std::string const mBody;
};

} // namespace magicstar::packet_adapters
