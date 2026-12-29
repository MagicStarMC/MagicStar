#include "MagicStar/Translation/Display.h"

#include "MagicStar/PacketAdapters/Common/LegacyMap.h"
#include "MagicStar/PacketAdapters/Common/LegacyScoreboard.h"
#include "MagicStar/PacketAdapters/Common/StartGameSnapshot.h"
#include "MagicStar/PacketAdapters/P975/P975Environment.h"

#include <array>

namespace magicstar::translation {
using namespace packet_adapters;
namespace {
using detail::PacketCursor;
using detail::StartGameWriter;

constexpr std::size_t displayLimit = 8U * 1024 * 1024;

Delivery modernScores(Frame frame) {
    PacketCursor in(frame.body);
    const auto action = in.byte();
    const auto count = in.var32();
    if (!in.valid() || action > 1 || count > 65535) return {Action::Malformed};
    StartGameWriter out;
    if (frame.id == 112) out.byte(action);
    out.varUInt32(count);
    for (std::uint32_t n = 0; n < count && in.valid(); ++n) {
        const auto entry = in.var64();
        if (frame.id == 112) {
            out.varUInt64(entry);
            out.boolean(action == 0);
            if (!action) out.varUInt64(in.var64());
            continue;
        }
        const auto objective = in.readString();
        const auto score = in.little32();
        const auto kind = action ? 0 : in.byte();
        constexpr std::string_view tags[]{"remove", "changeplayer", "changeentity", "changefakeplayer"};
        if (kind > 3 || (!action && !kind)) return {Action::Malformed};
        out.varUInt32(kind);
        out.string(tags[kind]);
        out.varUInt64(entry);
        if (action) {
            // Classic removes include an ignored score and sometimes no objective.
            out.boolean(!objective.empty());
            if (!objective.empty()) out.string(objective);
        } else {
            out.string(objective);
            out.little32(score);
            if (kind == 3) out.string(in.readString());
            else out.varUInt64(in.var64());
        }
    }
    if (!in.finished()) return {Action::Malformed};
    if (out.bytes.size() > displayLimit) return {Action::Unsupported};
    return Delivery::replace(frame.id, out.bytes);
}

Delivery classicSourceMap(int target, std::string_view body) {
    // The tracking list (not the map origin) uses unsigned block Y before 944.
    const bool optionals = target >= 2168;
    PacketCursor in(body);
    StartGameWriter out;
    out.varUInt64(in.var64());
    const auto flags = in.var32();
    if ((flags & ~14U) != 0) return {Action::Unsupported};
    if (!optionals) out.varUInt32(flags);
    out.byte(in.byte());
    out.boolean(in.boolean());
    for (int i = 0; i < 3; ++i) out.varUInt32(in.var32());
    const auto present = [&](bool value) {
        if (optionals) out.boolean(value);
        return value;
    };
    const auto colour = [&] {
        const auto rgba = in.var32();
        if (optionals) out.little32((rgba & 0xff00ff00U) | ((rgba & 255U) << 16) | ((rgba >> 16) & 255U));
        else out.varUInt32(rgba);
    };
    if (present(flags & 8)) {
        const auto count = in.count(in.var32(), 1);
        out.varUInt32(count);
        for (unsigned i = 0; i < count && in.valid(); ++i) out.varUInt64(in.var64());
    }
    if (present(flags != 0)) out.byte(in.byte());
    if (present(flags & 4)) {
        const auto objects = in.count(in.var32(), 5);
        out.varUInt32(objects);
        for (unsigned i = 0; i < objects && in.valid(); ++i) {
            const auto type = in.little32();
            if (type > 1) return {Action::Malformed};
            out.little32(type);
            if (present(type == 0)) out.varUInt64(in.var64());
            if (present(type == 1)) {
                out.varUInt32(in.var32());
                const auto y = in.signed32();
                if (optionals) out.varSigned32(y);
                else out.varUInt32(static_cast<std::uint32_t>(y));
                out.varUInt32(in.var32());
            }
        }
        if (optionals) out.boolean(true);
        const auto icons = in.count(in.var32(), 6);
        out.varUInt32(icons);
        for (unsigned i = 0; i < icons && in.valid(); ++i) {
            out.bytes.append(in.readBytes(4));
            out.string(in.readString());
            colour();
        }
    } else if (optionals) {
        // The target carries a separate presence bit for the decorations.
        out.boolean(false);
    }
    if (flags & 2) {
        std::array<unsigned, 4> rect{};
        for (auto& coordinate : rect) {
            if (optionals) out.boolean(true);
            const auto value = in.signed32();
            if (value < 0 || value > 128) return {Action::Malformed};
            coordinate = static_cast<unsigned>(value);
            out.varSigned32(value);
        }
        const auto pixels = in.count(in.var32(), 1);
        const auto [width, height, x, y] = rect;
        if (x + width > 128 || y + height > 128 || pixels != width * height) return {Action::Malformed};
        if (optionals) out.boolean(true);
        out.varUInt32(pixels);
        for (unsigned i = 0; i < pixels && in.valid(); ++i) colour();
    } else if (optionals) out.bytes.append(5, '\0');
    if (!in.finished()) return {Action::Malformed};
    if (out.bytes.size() > displayLimit) return {Action::Unsupported};
    if (body == out.bytes) return {Action::Pass};
    return Delivery::replace(67, out.bytes);
}

bool readBoss(int source, std::string_view body, p975_environment::Boss& boss) {
    p975_environment::Cursor in{body};
    if (source <= 975) return p975_environment::readBoss975(in, boss);
    if (source >= 2193) return p975_environment::readBoss2225(in, boss);
    boss.boss = in.unique();
    boss.player = in.unique();
    boss.type = in.byte();
    auto begin = in.offset;
    in.text();
    boss.title = body.substr(begin, in.offset - begin);
    begin = in.offset;
    in.text();
    boss.filtered = body.substr(begin, in.offset - begin);
    begin = in.offset;
    in.scalar();
    boss.health = body.substr(begin, in.offset - begin);
    boss.colour = in.byte();
    boss.overlay = in.byte();
    return in.complete() && boss.type <= 8 && boss.colour <= 7 && boss.overlay <= 4;
}

} // namespace

Delivery scoreboard(Route route, Frame frame, std::vector<std::string>& before) {
    if (frame.body.size() > displayLimit || (frame.id != 108 && frame.id != 112)) return {Action::Malformed};
    if ((route.host <= 1001) == (route.client <= 1001)) return {Action::Pass};
    if (route.host <= 1001) return modernScores(frame);
    if (frame.id == 112) {
        std::string output;
        if (!ProjectLegacyScoreIdentities(frame.body, output)) return {Action::Malformed};
        return Delivery::replace(112, output);
    }
    std::vector<std::string> runs;
    if (!ProjectLegacyScores(frame.body, runs)) return {Action::Malformed};
    if (runs.empty()) return {Action::Omit};
    // Validate the whole batch before publishing even its first change.
    for (std::size_t i = 0; i + 1 < runs.size(); ++i) before.push_back(Frame::encode(108, runs[i]));
    return Delivery::replace(108, runs.back());
}

Delivery mapUpdate(Route route, std::string_view body) {
    if (body.size() > displayLimit) return {Action::Malformed};
    if (route.host <= 1001) {
        if (route.client >= 944 && route.client <= 1001) return {Action::Pass};
        return classicSourceMap(route.client, body);
    }
    if (route.client >= 2168) return {Action::Pass};
    std::string output;
    if (!ProjectLegacyMap(route.client, body, output)) return {Action::Omit};
    return Delivery::replace(67, output);
}

Delivery bossNotice(Route route, std::string_view body) {
    p975_environment::Boss boss;
    if (body.size() > kP975EnvironmentBodyBudget || !readBoss(route.host, body, boss)) return {Action::Malformed};
    if (p975_environment::hasPlayer(boss)) return {Action::Omit};
    const auto classic = route.client <= 975;
    if (route.host <= 975 && classic) {
        if (route.client >= 776 || (boss.type != 0 && boss.type != 5)) return {Action::Pass};
        // Keep the original screen flags and colour even for the single-title layout.
        const auto fields = static_cast<std::size_t>(boss.title.data() - body.data());
        std::string single(body.substr(0, fields));
        single.append(boss.filtered.size() > 1 ? boss.filtered : boss.title);
        single.append(body.substr(fields + boss.title.size() + boss.filtered.size()));
        return Delivery::replace(74, single);
    }
    if (p975_environment::hasColour(boss) && classic != (route.host <= 975)) {
        if (classic && (boss.colour == 0 || boss.colour == 6)) return {Action::Omit};
        if (classic && boss.colour == 7) boss.colour = 6;
        else if (!classic && boss.colour == 6) boss.colour = 7;
    }
    StartGameWriter out;
    out.bytes.append(boss.boss);
    if (classic) {
        out.varUInt32(boss.type);
        if (boss.type == 0 || boss.type == 5) {
            if (route.client < 776) out.bytes.append(boss.filtered.size() > 1 ? boss.filtered : boss.title);
            else out.bytes.append(boss.title).append(boss.filtered);
        }
        if (boss.type == 0 || boss.type == 4) out.bytes.append(boss.health);
        if (boss.type == 0 || boss.type == 6) out.little16(0);
        if (p975_environment::hasColour(boss)) {
            out.varUInt32(boss.colour);
            out.varUInt32(boss.overlay);
        }
    } else {
        if (boss.flags) return {Action::Omit};
        if (route.client < 2193) out.varUInt64(0);
        out.byte(static_cast<std::uint8_t>(boss.type));
        out.bytes.append(boss.title).append(boss.filtered).append(boss.health);
        out.byte(static_cast<std::uint8_t>(boss.colour));
        out.byte(static_cast<std::uint8_t>(boss.overlay));
    }
    if (out.bytes == body) return {Action::Pass};
    return Delivery::replace(74, out.bytes);
}

Delivery bossRequest(Route route, std::string_view body, std::int64_t player) {
    // A client never chooses a different player for an explicit-ID request.
    if (player == -1 || body.size() > kP975EnvironmentBodyBudget) return {Action::Omit};
    PacketCursor in(body);
    const auto boss = in.var64();
    if (route.client >= 1001 && route.client < 2193 && in.signed64() != player) return {Action::Omit};
    const auto type = route.client <= 975 ? in.var32() : in.byte();
    if (type != 1 && type != 3 && type != 8) return {Action::Omit};
    if (route.client <= 975) {
        if (in.signed64() != player) return {Action::Omit};
    } else {
        in.string();
        in.string();
        in.finiteFloat();
        if (in.byte() > 7 || in.byte() > 4) return {Action::Omit};
    }
    if (!in.finished()) return {Action::Omit};
    StartGameWriter out;
    out.varUInt64(boss);
    if (route.host <= 975) {
        out.varUInt32(type);
        out.varSigned64(player);
    } else {
        if (route.host < 2193) out.varSigned64(player);
        out.byte(static_cast<std::uint8_t>(type));
        out.bytes.append(8, '\0');
    }
    if (body == out.bytes) return {Action::Pass};
    return Delivery::replace(74, out.bytes);
}

} // namespace magicstar::translation
