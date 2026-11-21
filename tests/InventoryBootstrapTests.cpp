#include "MagicStar/Runtime/P2168InventoryBootstrap.h"

#include <cstddef>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

namespace magicstar::tests {
namespace {

struct MockPacket {
    std::string bytes;

    std::string_view body() const noexcept { return bytes; }
};

struct MockItemBinding {};

using Bootstrap = P2168InventoryBootstrap<MockPacket, MockItemBinding>;
using Delivery = P2168InventoryDelivery;
using Status = packet_adapters::P2168InventoryStatus;

void require(bool condition, char const* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void testImmediateAndInvalidRoutes() {
    Bootstrap bootstrap;
    Bootstrap::BindingPtr binding;
    Bootstrap::Batch batch;
    auto published = std::make_shared<const MockItemBinding>();
    auto competing = std::make_shared<const MockItemBinding>();

    require(!bootstrap.ready() && !bootstrap.binding(), "fresh bootstrap exposed a binding");
    require(!bootstrap.releaseBatchOrPublish(published, batch), "registry published before its send began");

    std::unique_ptr<MockPacket> missing;
    require(bootstrap.route(Status::Converted, missing, binding) == Delivery::kRejected,
            "pending registry accepted a missing packet");

    auto packet = std::make_unique<MockPacket>("converted");
    const auto* original = packet.get();
    require(bootstrap.route(Status::Malformed, packet, binding) == Delivery::kRejected && packet.get() == original,
            "pending registry consumed a malformed packet");
    require(bootstrap.route(Status::TooLarge, packet, binding) == Delivery::kRejected && packet.get() == original,
            "pending registry consumed a packet with oversized bootstrap conversion");
    require(bootstrap.route(Status::Converted, packet, binding) == Delivery::kImmediate
                && packet.get() == original && !binding,
            "empty pending queue did not allow an immediate bootstrap conversion");

    require(bootstrap.beginRegistrySend(), "registry send did not begin");
    require(!bootstrap.beginRegistrySend(), "sending registry accepted a repeated begin");
    require(!bootstrap.releaseBatchOrPublish({}, batch) && !bootstrap.ready(), "null registry binding published");
    require(bootstrap.releaseBatchOrPublish(published, batch) && batch.empty()
                && bootstrap.ready() && bootstrap.binding() == published,
            "empty queue did not publish the exact registry binding");
    require(!bootstrap.beginRegistrySend() && !bootstrap.releaseBatchOrPublish(competing, batch)
                && bootstrap.binding() == published,
            "sent registry accepted a replacement send or binding");

    require(bootstrap.route(Status::Unsupported, missing, binding) == Delivery::kRejected && !binding,
            "sent registry accepted a missing packet");
    require(bootstrap.route(Status::Malformed, packet, binding) == Delivery::kRejected && !binding,
            "sent registry supplied a binding for a malformed packet");
    require(bootstrap.route(Status::Unsupported, packet, binding) == Delivery::kImmediate
                && packet.get() == original && binding == published,
            "sent registry did not expose its exact binding for immediate conversion");
}

void testReentrantDrainOrder() {
    Bootstrap bootstrap;
    Bootstrap::BindingPtr binding;
    auto published = std::make_shared<const MockItemBinding>();
    auto early = std::make_unique<MockPacket>();
    auto following = std::make_unique<MockPacket>("following");

    require(bootstrap.route(Status::Unsupported, early, binding) == Delivery::kDeferred && !early && !binding,
            "unsupported packet with an empty body was not deferred");
    require(bootstrap.route(Status::Converted, following, binding) == Delivery::kDeferred && !following && !binding,
            "bootstrap conversion overtook a deferred packet");
    require(bootstrap.beginRegistrySend(), "registry send with queued packets did not begin");

    Bootstrap::Batch batch;
    require(!bootstrap.releaseBatchOrPublish({}, batch) && batch.empty(), "null binding released a queued batch");
    require(bootstrap.releaseBatchOrPublish(published, batch) && batch.size() == 2
                && batch[0]->body().empty() && batch[1]->body() == "following" && !bootstrap.binding(),
            "first batch lost ownership, order or the publication barrier");
    require(!bootstrap.releaseBatchOrPublish(published, batch) && !bootstrap.ready(),
            "registry published with a batch still in the caller's output");

    auto reentrant = std::make_unique<MockPacket>("reentrant");
    require(bootstrap.route(Status::Converted, reentrant, binding) == Delivery::kDeferred && !reentrant && !binding,
            "reentrant conversion overtook an in-flight batch");
    batch.clear();
    require(bootstrap.releaseBatchOrPublish(published, batch) && batch.size() == 1
                && batch[0]->body() == "reentrant" && !bootstrap.ready() && !bootstrap.binding(),
            "reentrant batch did not keep publication pending");
    batch.clear();
    require(bootstrap.releaseBatchOrPublish(published, batch) && batch.empty()
                && bootstrap.ready() && bootstrap.binding() == published,
            "registry binding stayed hidden after all batches drained");
}

void testPacketBudgetAcrossBatches() {
    Bootstrap bootstrap;
    Bootstrap::BindingPtr binding;
    auto published = std::make_shared<const MockItemBinding>();
    require(bootstrap.beginRegistrySend(), "packet budget registry send did not begin");
    for (std::size_t index = 0; index < 511; ++index) {
        auto packet = std::make_unique<MockPacket>();
        require(bootstrap.route(Status::Unsupported, packet, binding) == Delivery::kDeferred && !packet,
                "packet budget rejected a packet within its cap");
    }

    Bootstrap::Batch batch;
    require(bootstrap.releaseBatchOrPublish(published, batch) && batch.size() == 511,
            "packet budget first batch was incomplete");
    auto last = std::make_unique<MockPacket>();
    auto overflow = std::make_unique<MockPacket>();
    require(bootstrap.route(Status::Unsupported, last, binding) == Delivery::kDeferred && !last,
            "packet budget rejected its 512th packet");
    require(bootstrap.route(Status::Unsupported, overflow, binding) == Delivery::kRejected && overflow,
            "packet budget admitted a 513th packet while draining");

    batch.clear();
    require(bootstrap.releaseBatchOrPublish(published, batch) && batch.size() == 1,
            "packet budget second batch was incomplete");
    require(bootstrap.route(Status::Unsupported, overflow, binding) == Delivery::kRejected && overflow,
            "packet budget reset between batches");
    batch.clear();
    require(bootstrap.releaseBatchOrPublish(published, batch) && batch.empty() && bootstrap.ready(),
            "packet budget prevented publication after the final drain");
    require(bootstrap.route(Status::Unsupported, overflow, binding) == Delivery::kImmediate && binding == published,
            "packet budget restricted normal routing after publication");
}

void testBodyBudgetAcrossBatches() {
    Bootstrap bootstrap;
    Bootstrap::BindingPtr binding;
    auto published = std::make_shared<const MockItemBinding>();
    constexpr std::size_t budget = 8 * 1024 * 1024;

    auto oversized = std::make_unique<MockPacket>(std::string(budget + 1, 'x'));
    require(bootstrap.route(Status::Unsupported, oversized, binding) == Delivery::kRejected && oversized,
            "byte budget accepted a body larger than 8 MiB");
    oversized.reset();

    auto first = std::make_unique<MockPacket>(std::string(budget - 1, 'a'));
    require(bootstrap.route(Status::Unsupported, first, binding) == Delivery::kDeferred && !first,
            "byte budget rejected a body within its cap");
    require(bootstrap.beginRegistrySend(), "byte budget registry send did not begin");

    Bootstrap::Batch batch;
    require(bootstrap.releaseBatchOrPublish(published, batch) && batch.size() == 1 && batch[0]->body().size() == budget - 1,
            "byte budget first batch lost its body");
    auto last = std::make_unique<MockPacket>("b");
    auto overflow = std::make_unique<MockPacket>("c");
    require(bootstrap.route(Status::Converted, last, binding) == Delivery::kDeferred && !last,
            "byte budget rejected a body that fit exactly");
    require(bootstrap.route(Status::Converted, overflow, binding) == Delivery::kRejected && overflow,
            "byte budget ignored an in-flight body's bytes");

    batch.clear();
    require(bootstrap.releaseBatchOrPublish(published, batch) && batch.size() == 1 && batch[0]->body() == "b",
            "byte budget second batch lost its body");
    require(bootstrap.route(Status::Converted, overflow, binding) == Delivery::kRejected && overflow,
            "byte budget reset between batches");
    batch.clear();
    require(bootstrap.releaseBatchOrPublish(published, batch) && batch.empty() && bootstrap.ready(),
            "byte budget prevented publication after the final drain");
}

} // namespace

void runInventoryBootstrapTests() {
    testImmediateAndInvalidRoutes();
    testReentrantDrainOrder();
    testPacketBudgetAcrossBatches();
    testBodyBudgetAcrossBatches();
}

} // namespace magicstar::tests
