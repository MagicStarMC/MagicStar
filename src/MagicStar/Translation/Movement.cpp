#include "MagicStar/Translation/Movement.h"

#include "MagicStar/PacketAdapters/P2225/P2225PlayerAuthInput.h"
#include "MagicStar/Translation/StackRequest.h"
#include "MagicStar/Translation/Transaction.h"

namespace magicstar::translation {
using namespace packet_adapters;
namespace {
template<class Status>
Status nested(Action action) {
    if (action == Action::Replace) return Status::Converted;
    if (action == Action::Malformed) return Status::Malformed;
    return Status::Unsupported;
}

Action bitsetMovement(Route route, std::string& frame, const StackScope& scope) {
    using Layout = LegacyPlayerAuthInputLayout;
    using Status = PlayerAuthInputConversionStatus;
    std::string output;
    auto convert = [&]<Layout layout>() {
        return convertLegacyPlayerAuthInput<layout>(route.host, frame, output,
            [&](std::string_view bytes, std::size_t& consumed, std::string& body) {
                return nested<P2225InventoryConversionStatus>(
                    interactionPrefix(route.direction(scope.exchange.direction), bytes, scope.exchange, consumed, body));
            },
            [&](std::string_view bytes, std::size_t& consumed, std::string& body) {
                return nested<ItemStackRequestConversionStatus>(StackRequest(route, bytes, scope).prefix(consumed, body));
            });
    };
    const auto layout = wire_layout::forProtocol(route.client).movement;
    const auto status = layout == wire_layout::Movement::Bits685 ? convert.template operator()<Layout::P685>()
        : layout == wire_layout::Movement::Bits712 ? convert.template operator()<Layout::P712>()
        : layout == wire_layout::Movement::Bits729 ? convert.template operator()<Layout::P729>()
        : layout == wire_layout::Movement::Bits748 ? convert.template operator()<Layout::P748>()
        : convert.template operator()<Layout::Modern>();
    if (status == Status::OmitFrame) return Action::Omit;
    if (status == Status::Unsupported) return Action::Unsupported;
    if (status != Status::Converted) return Action::Malformed;
    frame.swap(output);
    return Action::Replace;
}

Action listMovement(Route route, std::string& frame, const StackScope& scope) {
    auto packet = Frame::primary(frame);
    if (!packet || packet->id != 144) return Action::Malformed;
    const auto body = packet->body;
    detail::PacketCursor in(body);
    auto floats = [&](unsigned n) {
        const auto begin = in.offset();
        for (unsigned i = 0; i < n; ++i) in.finiteFloat();
        return body.substr(begin, in.offset() - begin);
    };
    const auto position = floats(8);
    const auto outer = wire_layout::forProtocol(route.client).movement == wire_layout::Movement::WrappedList;
    detail::MovementFlags flags;
    const auto count = !outer || in.boolean() ? in.var32() : 0U;
    if (count > detail::MovementFlags::count) return Action::Malformed;
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto flag = in.signed32();
        if (static_cast<unsigned>(flag) >= detail::MovementFlags::count || flags[flag]) return Action::Malformed;
        flags.set(flag);
    }
    const auto input = in.var32();
    const auto play = in.var32();
    const auto model = in.signed32();
    if (!in.valid() || model < 0 || play > 8 || input > 5 || model > 2) return Action::Malformed;
    const auto angles = floats(2);
    const auto tick = in.offset();
    in.var64();
    floats(3);
    const auto tickAndDelta = body.substr(tick, in.offset() - tick);
    std::array<std::string_view, 5> fields{};
    std::string interaction, request;
    constexpr unsigned intent[] = {34, 36, 35, 45, 45};
    for (unsigned i = 0; i < fields.size(); ++i) {
        const auto present = (!outer || in.boolean()) && in.boolean();
        if (!in.valid() || present != flags[intent[i]]) return Action::Malformed;
        if (!present) continue;
        const auto begin = in.offset();
        if (i < 2) {
            std::size_t consumed{};
            const auto suffix = body.substr(begin);
            const auto status = i == 0
                ? interactionPrefix(route.direction(scope.exchange.direction), suffix, scope.exchange, consumed, interaction)
                : StackRequest(route, suffix, scope).prefix(consumed, request);
            if (status != Action::Replace) return status;
            in.skip(consumed);
            fields[i] = i == 0 ? interaction : request;
        } else {
            if (i == 2) {
                const auto actions = in.count(in.var32(), 5);
                if (actions > kP2225PlayerBlockActionLimit) return Action::Malformed;
                for (std::uint32_t a = 0; a < actions; ++a) {
                    switch (in.signed32()) {
                    case 0: case 1: case 2: case 18: case 26: case 27: break;
                    default: return Action::Unsupported;
                    }
                    in.vars(4);
                }
            } else if (i == 3) floats(2);
            else in.var64();
            fields[i] = body.substr(begin, in.offset() - begin);
        }
    }
    const auto tail = floats(7);
    if (!in.finished()) return Action::Malformed;
    if (!detail::isP2225ClientMode(input, play, model)) return Action::Omit;
    // The final flag changed from an internal update to offhand swap.
    if (route.client == 2259 && flags[65]) return Action::Unsupported;
    const detail::MovementFields data{
        position, flags, input, play, static_cast<std::uint32_t>(model), angles, tickAndDelta, fields, tail};
    std::string output;
    output.reserve(frame.size() + 8);
    wire::appendVarUInt32(output, 144);
    if (!data.write(route.host, output) || output.size() > kPlayerAuthInputFrameBudget) return Action::Unsupported;
    if (frame == output) return Action::Pass;
    frame.swap(output);
    return Action::Replace;
}
} // namespace

Action movement(Route route, std::string& frame, const StackScope& scope) {
    if (frame.size() > kPlayerAuthInputFrameBudget) return Action::Malformed;
    const auto layout = wire_layout::forProtocol(route.client).movement;
    if (layout == wire_layout::Movement::Unknown) return Action::Unsupported;
    return layout == wire_layout::Movement::List || layout == wire_layout::Movement::WrappedList
        ? listMovement(route, frame, scope) : bitsetMovement(route, frame, scope);
}

} // namespace magicstar::translation
