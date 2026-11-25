#pragma once

#include "mc/deps/core/utility/BinaryStream.h"
#include "mc/network/Packet.h"

#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <variant>

namespace magicstar::native {

class OwnedBodyPacket final : public ::Packet {
    using SharedBody = std::shared_ptr<const std::string>;

public:
    OwnedBodyPacket(::Packet const& canonicalPacket, std::string body)
    : Packet(canonicalPacket), mId(canonicalPacket.getId()), mName(canonicalPacket.getName()), mBody(std::move(body)) {}

    OwnedBodyPacket(SharedBody body, ::Packet const& canonicalPacket)
    : Packet(canonicalPacket), mId(canonicalPacket.getId()), mName(canonicalPacket.getName()), mBody(std::move(body)) {
        if (!std::get<SharedBody>(mBody)) throw std::invalid_argument("A shared packet body must have storage");
    }

    MinecraftPacketIds getId() const override { return mId; }
    std::string_view getName() const override { return mName; }
    std::string_view body() const noexcept {
        if (const auto* shared = std::get_if<SharedBody>(&mBody)) return **shared;
        return std::get<std::string>(mBody);
    }
    void write(BinaryStream& stream) const override { stream.mBuffer.append(body()); }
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
    std::variant<std::string, SharedBody> const mBody;
};

} // namespace magicstar::native
