#include "MagicStar/Native/P2168BackendBusiness.h"

#include "MagicStar/BackendProfile.h"
#include "MagicStar/Native/OwnedBodyPacket.h"
#include "MagicStar/Native/PacketBodyDigest.h"
#include "mc/deps/core/utility/BinaryStream.h"

#include <utility>

static_assert(magicstar::backend::kProtocol == 2168, "Native business conversion requires a 2168 backend");

namespace magicstar::native {

namespace {

using packet_adapters::P2168BackendBusinessStatus;

[[nodiscard]] bool HasPreparedBusinessBody(P2168BackendBusinessStatus status) {
    return status == P2168BackendBusinessStatus::Converted ||
           status == P2168BackendBusinessStatus::VerifiedPassThrough;
}

} // namespace

P2168BackendBusinessStatus PrepareP2168NativeBusinessEgressForP2225(
    const ::Packet& source,
    std::string_view target_definitions,
    const packet_adapters::P2168BackendBusinessPublication& publication,
    P2168PreparedNativeBusinessEgress& output
) {
    const auto id = static_cast<std::uint32_t>(source.getId());
    if (packet_adapters::P2168BackendBusinessEgressRoute(id) == packet_adapters::P2168BackendBusinessDisposition::Reject) {
        return P2168BackendBusinessStatus::Rejected;
    }

    BinaryStream stream;
    source.write(stream);
    P2168PreparedNativeBusinessEgress prepared;
    const auto status = packet_adapters::DispatchP2168BusinessToP2225(
        id, stream.mBuffer, target_definitions, publication, prepared.delivery, Sha256Lowercase
    );
    if (!HasPreparedBusinessBody(status)) {
        return status;
    }

    prepared.packet = std::make_unique<OwnedBodyPacket>(source, std::string(prepared.delivery.body()));
    output = std::move(prepared);
    return status;
}

P2168BackendBusinessStatus PrepareP2225NativeBusinessIngressForP2168(
    std::uint32_t id, std::string_view body, std::string& output
) {
    std::string prepared_body;
    const auto status = packet_adapters::DispatchP2225BusinessToP2168(id, body, prepared_body);
    if (HasPreparedBusinessBody(status)) {
        output.swap(prepared_body);
    }
    return status;
}

} // namespace magicstar::native
