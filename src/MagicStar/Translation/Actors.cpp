#include "MagicStar/Translation/Actors.h"

#include "MagicStar/PacketAdapters/P944/P944Actor.h"

namespace magicstar::translation {
using namespace packet_adapters;
namespace {
using Status = P2225ActorDataConversionStatus;
using View = detail::P2225ActorEnvelope;

Delivery encode(Frame source, Status status, std::string_view body) {
    if (status == Status::Malformed || status == Status::TooLarge) return {Action::Malformed};
    if (status != Status::Converted) return {Action::Omit};
    if (source.body == body) return {Action::Pass};
    return Delivery::replace(source.id, body);
}

Status parse(Route route, Frame frame, const ItemCodec& items, View& view) {
    detail::StartGameCursor in(frame.body);
    const auto id = frame.id;
    if (id == 13) {
        const auto [offset, length] = detail::ReadP2225AddActorPrefix(in);
        if (!in.valid()) return Status::Malformed;
        view.actor_type = frame.body.substr(offset, length);
    } else if (id == 12 || id == 15) {
        if (id == 12) {
            in.skip(16);
            in.string();
            in.var64();
            in.string();
            for (unsigned i = 0; i < 9; ++i) in.finiteFloat();
        } else {
            in.var64();
            in.var64();
        }
        if (!in.valid()) return Status::Malformed;
        view.item_offset = in.offset();
        ItemCodec::Cursor stack(frame.body.substr(view.item_offset));
        if (!items.read(stack, view.item)) return Status::Malformed;
        in.skip(stack.offset());
        view.item_end = in.offset();
        if (id == 12) in.var32();
        else for (unsigned i = 0; i < 6; ++i) in.finiteFloat();
    } else if (id == 39) in.var64();
    else return Status::Unsupported;

    view.metadata_offset = in.offset();
    using Selector = detail::ActorMetadataSelector;
    const auto status = detail::ReadP2225ActorMetadata(in, view.metadata,
        wire_layout::forProtocol(route.host).metadata == wire_layout::Metadata::Selector
            ? Selector::TypeAndSelector : Selector::LegacyTypeOnly);
    if (status != Status::Converted || view.metadata.size() > 4096) return Status::Malformed;
    view.metadata_end = in.offset();
    if (id == 15) in.boolean();
    else {
        detail::ReadP2225ActorProperties(in);
        if (id == 39) in.var64();
        else {
            if (id == 12) detail::ReadP2225AbilityData(in);
            detail::ReadP2225ActorLinks(in);
            view.passenger_offset = in.offset();
            if (route.host >= 2225) view.passenger_present = detail::ReadP2225PassengerOfBlock(in);
            view.passenger_end = in.offset();
            if (id == 12) { in.string(); in.skip(4); }
        }
    }
    if (!in.finished()) return Status::Malformed;
    if (view.passenger_present && route.client < 2225) return Status::Unsupported;
    return Status::Converted;
}
} // namespace

Delivery actor(Route route, Frame frame, Exchange exchange) {
    if (frame.body.size() > kP2225ActorDataBodyBudget) return {Action::Malformed};
    const ItemCodec codec({route.host, route.client}, frame.id, exchange);
    View view;
    const auto status = parse(route, frame, codec, view);
    if (status != Status::Converted) return encode(frame, status, {});
    const auto item = [&](const auto& value, auto& writer) {
        if (!codec.write(writer, value)) {
            if (frame.id == 12) codec.air(writer);
            else writer.unsupported();
        }
    };
    const auto project = [&](std::uint32_t state) { return exchange.blocks.display(state); };
    std::string body;
    if (wire_layout::forProtocol(route.client).metadata == wire_layout::Metadata::Type) {
        const auto result = route.client <= 944
            ? detail::WriteLegacyClientActor(frame.id, frame.body, body, view, route.client, item, project)
            : detail::WriteLegacyActorEnvelope(frame.body, view, body, item, project);
        return encode(frame, result, body);
    }

    ItemCodec::Writer out;
    if (view.item_end) {
        out.append(frame.body.substr(0, view.item_offset));
        item(view.item, out);
    }
    out.append(frame.body.substr(view.item_end, view.metadata_offset - view.item_end));
    out.var32(static_cast<std::uint32_t>(view.metadata.size()));
    for (const auto& entry : view.metadata) {
        out.var32(entry.key);
        out.var32(entry.type);
        const auto type = static_cast<char>(entry.type);
        out.append({&type, 1});
        const auto block = entry.key == 23 ||
            (entry.key == 16 && !CanonicalP2225DisplayMinecartType(view.actor_type).empty());
        if (block && entry.type == 2 && entry.integer) {
            const auto mapped = project(std::bit_cast<std::uint32_t>(entry.integer));
            if (!mapped) return {Action::Omit};
            detail::P975Signed32(out, std::bit_cast<std::int32_t>(*mapped));
        } else out.append(frame.body.substr(entry.value_offset, entry.end - entry.value_offset));
    }
    auto copied = view.metadata_end;
    if (view.passenger_offset) {
        out.append(frame.body.substr(copied, view.passenger_offset - copied));
        if (route.client >= 2225) {
            if (route.host >= 2225)
                out.append(frame.body.substr(view.passenger_offset, view.passenger_end - view.passenger_offset));
            else out.zero();
        }
        copied = view.passenger_end;
    }
    out.append(frame.body.substr(copied));
    if (out.finish(body) != P2225InventoryConversionStatus::Converted) return {Action::Omit};
    return encode(frame, Status::Converted, body);
}

Delivery playerAttributes(Route route, Frame frame) {
    if (!P121ReadinessBit(route.client) && !P120ReadinessBit(route.client)) return {Action::Pass};
    std::string output;
    Status status;
    switch (frame.id) {
    case 29: status = ConvertP2225UpdateAttributesToP121(route.client, frame.body, output); break;
    case 187: status = ConvertP2225UpdateAbilitiesToP121(route.client, frame.body, output); break;
    case 41:
        if (route.client > 686) return {Action::Pass};
        status = ConvertP2225SetActorLinkToP121(frame.body, output);
        break;
    default: return {Action::Unsupported};
    }
    return encode(frame, status, output);
}

Delivery actorDelta(Route route, std::string_view body) {
    detail::PacketCursor in(body);
    if (!in.var64()) return {Action::Malformed};
    const auto prefix = in.offset();
    unsigned flags = route.host <= 1001 ? in.little16() : 0;
    // Stock 975/1001 set the six reserved high bits (fc60, fc68, ...).
    // They carry no position, rotation or completion fields.
    flags &= 0x3ffU;
    std::array<std::string_view, 6> values;
    for (unsigned i = 0; i < 6; ++i) {
        const auto present = route.host <= 1001 ? (flags & (1U << i)) != 0 : in.boolean();
        if (!present) continue;
        flags |= 1U << i;
        const auto start = in.offset();
        if (i < 3) in.finiteFloat();
        else in.byte();
        values[i] = body.substr(start, in.offset() - start);
    }
    if (route.host >= 2168) {
        for (unsigned i = 6; i < 10; ++i) if (in.boolean()) flags |= 1U << i;
    }
    const auto ticks = in.offset();
    if (route.host >= 2193) in.var64();
    if (!in.finished()) return {Action::Malformed};
    std::string output(body.substr(0, prefix));
    if (route.client <= 1001) {
        // BDS leaves all unused bits set. Bit 9 was reserved through 944
        // and became ForceCompletion in 975.
        const unsigned reserved = route.client < 975 ? 0xfeU : 0xfcU;
        output.push_back(static_cast<char>(flags));
        output.push_back(static_cast<char>((flags >> 8) | reserved));
        for (auto value : values) output.append(value);
    } else {
        for (auto value : values) {
            output.push_back(static_cast<char>(!value.empty()));
            output.append(value);
        }
        for (unsigned i = 6; i < 10; ++i) output.push_back(static_cast<char>((flags >> i) & 1));
        if (route.client >= 2193) {
            if (route.host >= 2193) output.append(body.substr(ticks));
            else output.push_back(0);
        }
    }
    if (output == body) return {Action::Pass};
    return Delivery::replace(111, output);
}

} // namespace magicstar::translation
