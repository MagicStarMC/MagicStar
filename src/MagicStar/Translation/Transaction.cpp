#include "MagicStar/Translation/Transaction.h"

#include "MagicStar/PacketAdapters/P975/P975Item.h"

#include <cmath>

namespace magicstar::translation {
using namespace packet_adapters;
namespace {
enum class Form { Packet, Embedded };

struct Transaction {
    ProtocolPair version;
    Form form;
    Exchange exchange;
    ItemCodec::Cursor in;
    ItemCodec::Writer out;
    ItemCodec codec{version, 30, exchange};

    void byte(std::int32_t value) {
        const auto b = static_cast<char>(value);
        out.append({&b, 1});
    }
    void number(std::int32_t value) { detail::P975Signed32(out, value); }
    bool legacy(int protocol) const {
        return form == Form::Embedded ? protocol <= 1001 : protocol <= 975;
    }
    static bool tagged(int protocol) { return protocol == 1001 || protocol == 2168; }

    bool request() {
        const auto id = in.signed32();
        number(id);
        const auto slots = id < -1 && id % 2 == 0;
        const auto standalone = form == Form::Packet;
        const auto oldCount = standalone && id != 0 && !slots;
        if (!legacy(version.source) && in.boolean() != slots) return false;
        if (!legacy(version.target)) byte(slots);
        if (!slots) {
            if (legacy(version.source) && oldCount && in.var32()) return false;
            if (legacy(version.target) && oldCount) out.zero();
            return in.valid();
        }
        const auto start = in.offset();
        const auto count = in.var32();
        if (count > 256 || !in.countFits(count, 2)) return false;
        for (std::uint32_t i = 0; i < count; ++i) {
            in.byte();
            if (in.slice().size() > 4096) return false;
        }
        out.append(in.since(start));
        return in.valid();
    }

    bool optional(int source, int target, bool expected) {
        if (source >= 1001) {
            const auto present = !tagged(source) || in.boolean();
            if ((present && in.boolean()) != expected) return false;
        }
        if (target >= 1001) {
            if (tagged(target)) out.one();
            byte(expected);
        }
        return in.valid();
    }

    bool actions() {
        const auto count = in.var32();
        if (count > 512 || !in.countFits(count, 4)) return false;
        out.var32(count);
        for (std::uint32_t i = 0; i < count; ++i) {
            const auto source = in.var32();
            if (source != 0 && source != 2 && source != 3 && source != 99999) return false;
            out.var32(source);
            const auto hasWindow = source == 0 || source == 99999;
            if (!optional(version.source, version.target, hasWindow)) return false;
            if (hasWindow) {
                const auto id = version.source >= 1001 ? static_cast<std::int8_t>(in.byte()) : in.signed32();
                if (id < -128 || id > 127) return false;
                if (version.target >= 1001) byte(id);
                else number(id);
            }
            if (!optional(version.source, version.target, source == 2)) return false;
            if (source == 2) out.var32(in.var32());
            out.var32(in.var32());
            if (!codec.transfer(in, out) || !codec.transfer(in, out)) return false;
        }
        return in.valid();
    }

    bool hand(int minimum) {
        const auto slot = version.source >= minimum ? in.byte() : 0;
        if (slot > 1) return false;
        if (version.target >= minimum) byte(slot);
        else if (slot) out.unsupported();
        return in.valid();
    }

    bool use(std::uint32_t kind) {
        if (kind == 3) {
            const auto start = in.offset();
            std::uint64_t runtime = 0;
            for (unsigned i = 0; i < 10; ++i) {
                const auto b = in.byte();
                if (i == 9 && b > 1) return false;
                runtime |= std::uint64_t(b & 127) << (i * 7);
                if (!(b & 128)) break;
            }
            if (!in.valid() || !runtime) return false;
            out.append(in.since(start));
        }
        const auto action = legacy(version.source) ? in.var32() : static_cast<std::uint32_t>(in.signed32());
        if (action > (kind == 2 ? 3U : 1U)) return false;
        if (legacy(version.target)) out.var32(action);
        else number(action);
        if (kind == 2) {
            const auto trigger = version.source <= 686 ? 0U : legacy(version.source) ? in.var32() : in.byte();
            if (trigger > 2) return false;
            if (version.target > 686) byte(trigger);
            number(in.signed32());
            const auto y = version.source <= 924 ? std::bit_cast<std::int32_t>(in.var32()) : in.signed32();
            if (version.target <= 924) out.var32(std::bit_cast<std::uint32_t>(y));
            else number(y);
            number(in.signed32());
            auto face = legacy(version.source) ? in.signed32() : static_cast<std::int8_t>(in.byte());
            if (face < -1 || face > 5) {
                if (action != 1) return false;
                face = -1;
            }
            if (legacy(version.target)) number(face);
            else byte(face);
        }
        const auto slot = in.signed32();
        if (slot < -1 || slot > 8) return false;
        number(slot);
        if (kind != 4 && !hand(kind == 2 ? 2193 : 2225)) return false;
        ItemCodec::Item held;
        if (!codec.read(in, held) || (slot < 0 && held.item_id)) return false;
        if (!codec.write(out, held)) out.unsupported();
        const auto start = in.offset();
        for (unsigned i = 0; i < (kind == 4 ? 3U : 6U); ++i) {
            auto coord = in.take(4);
            if (!in.valid() || !std::isfinite(std::bit_cast<float>(wire::little32(coord)))) return false;
        }
        out.append(in.since(start));
        if (kind == 4 && !hand(2225)) return false;
        if (kind == 2) {
            const auto block = in.var32();
            auto mapped = action == 1 ? std::optional<std::uint32_t>(0) : exchange.block(block);
            if (!mapped) out.unsupported();
            out.var32(mapped.value_or(0));
            const auto prediction = version.source <= 686 ? 0U : version.source <= 975 ? in.var32() : in.byte();
            const auto cooldown = version.source >= 944 ? in.byte() : 0;
            if (prediction > 1 || cooldown > 1) return false;
            if (version.target > 686) byte(prediction);
            if (version.target >= 944) byte(cooldown);
        }
        return in.valid();
    }

    Action project(std::string& body) {
        if (!request()) return Action::Malformed;
        std::uint32_t kind = 2;
        if (form == Form::Packet) {
            if (tagged(version.source) && !in.boolean()) return Action::Malformed;
            if (tagged(version.target)) out.one();
            kind = in.var32();
            if (kind > 4) return Action::Malformed;
            out.var32(kind);
            if (tagged(version.source) && !in.boolean()) return Action::Malformed;
            if (tagged(version.target)) out.one();
        } else {
            if (version.source == 2168 && (!in.boolean() || !in.boolean())) return Action::Malformed;
            if (version.target == 2168) { out.one(); out.one(); }
        }
        if (!actions() || (kind >= 2 && !use(kind)) || (form == Form::Packet && !in.finished()))
            return Action::Malformed;
        return out.finish(body) == P2225InventoryConversionStatus::Converted ? Action::Replace : Action::Unsupported;
    }
};
} // namespace

Delivery transaction(ProtocolPair protocols, Frame frame, Exchange exchange) {
    if (frame.id != 30 || frame.body.size() > kP2225InventoryBodyBudget) return {Action::Malformed};
    Transaction packet{protocols, Form::Packet, exchange, ItemCodec::Cursor(frame.body), {}};
    std::string output;
    const auto action = packet.project(output);
    if (action != Action::Replace) return {action};
    if (output == frame.body) return {Action::Pass};
    return Delivery::replace(frame.id, output);
}

Action interactionPrefix(ProtocolPair protocols, std::string_view input, Exchange exchange,
                         std::size_t& consumed, std::string& output) {
    Transaction embedded{protocols, Form::Embedded, exchange, ItemCodec::Cursor(input), {}};
    const auto action = embedded.project(output);
    if (action == Action::Replace) consumed = embedded.in.offset();
    return action;
}
} // namespace magicstar::translation
