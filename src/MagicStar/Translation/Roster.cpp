#include "MagicStar/Translation/Roster.h"
#include "MagicStar/PacketAdapters/P2225/P2225Roster.h"

#include <algorithm>
#include <charconv>

namespace magicstar::translation {
using namespace packet_adapters;
namespace {
using Cursor = detail::P2225RosterCursor;
using Writer = detail::P2225RosterWriter;

bool hexByte(std::string_view pair, char& value) {
    unsigned char byte{};
    const auto parsed = std::from_chars(pair.data(), pair.data() + pair.size(), byte, 16);
    if (parsed.ec != std::errc{} || parsed.ptr != pair.data() + pair.size()) return false;
    value = static_cast<char>(byte);
    return true;
}

bool colour(std::string_view text, char* result) {
    if (text.empty() || text == "#0") return true;
    if (text.front() != '#' || (text.size() != 7 && text.size() != 9)) return false;
    result[3] = static_cast<char>(255);
    for (std::size_t i = 0; i < text.size() / 2; ++i)
        if (!hexByte(text.substr(text.size() - 2 * i - 2, 2), result[i])) return false;
    return true;
}

bool skinTail(Cursor& in, auto& skin, bool trusted) {
    skin.Text(in.slice());
    std::string_view image;
    if (!detail::ReadRosterImage(in, image)) return false;
    skin.Raw(image);
    auto count = in.fixed32();
    if (!in.countFits(count, 21)) return false;
    skin.Count(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        if (!detail::ReadRosterImage(in, image)) return false;
        skin.Raw(image);
        const auto type = in.fixed32();
        const auto frames = in.take(4);
        const auto expression = in.fixed32();
        if (!in.valid() || type > 3 || expression > 1 ||
            !std::isfinite(std::bit_cast<float>(wire::little32(frames)))) return false;
        skin.Animation(type, frames, expression);
    }
    if (!detail::ReadRosterImage(in, image)) return false;
    skin.Raw(image);
    for (unsigned i = 0; i < 5; ++i) skin.Text(in.slice());
    const auto arm = in.slice();
    if (!arm.empty() && arm != "wide" && arm != "slim") return false;
    skin.Arm(arm == "slim" ? 0 : 1);
    char base[4]{};
    if (!colour(in.slice(), base)) return false;
    skin.Colour({base, 4});
    count = in.fixed32();
    if (!in.countFits(count, 5)) return false;
    skin.Count(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto id = in.slice();
        const auto name = in.slice();
        const auto type = std::ranges::find(detail::kRosterPieceNames, name);
        if (type == detail::kRosterPieceNames.end()) return false;
        const auto uuid = in.slice();
        if (uuid.size() != 36) return false;
        char raw[16]{};
        std::size_t pos = 0;
        for (unsigned b = 0; b < 16; ++b) {
            if ((b == 4 || b == 6 || b == 8 || b == 10) && uuid[pos++] != '-') return false;
            if (!hexByte(uuid.substr(pos, 2), raw[(b / 8) * 8 + 7 - b % 8])) return false;
            pos += 2;
        }
        const auto initial = in.boolean();
        const auto product = in.slice();
        skin.Piece(id, static_cast<std::uint32_t>(type - detail::kRosterPieceNames.begin()), {raw, 16}, initial, product);
    }
    count = in.fixed32();
    if (!in.countFits(count, 5)) return false;
    skin.Count(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto piece = in.slice();
        const auto n = in.fixed32();
        if (n > 4) return false;
        char shades[16]{};
        for (std::uint32_t j = 0; j < n; ++j)
            if (!colour(in.slice(), shades + 4 * j)) return false;
        auto name = piece;
        if (const auto it = std::ranges::find(detail::kRosterPieceNames, piece); it != detail::kRosterPieceNames.end())
            name = detail::kRosterShortPieceNames[it - detail::kRosterPieceNames.begin()];
        skin.Tint(name, {shades, 16});
    }
    for (unsigned i = 0; i < 5; ++i) skin.Flag(in.boolean());
    skin.Trust(trusted ? "true" : "false");
    skin.ProfileHash({});
    return in.valid();
}

struct Run {
    unsigned action;
    unsigned count{};
    std::string entries{};
    std::string trust{};
};
} // namespace

Delivery roster(Route route, std::string_view body, std::vector<std::string>& before) {
    if (body.size() > kP2225PlayerListBudget) return {Action::Malformed};
    Cursor in(body);
    detail::P2225RosterBudget budget{body.size()};
    const bool classic = route.host <= 1001;
    const std::uint8_t action = classic ? in.byte() : 0;
    const auto count = in.var32();
    if (action > 1 || count > 1000 || !in.countFits(count, 16)) return {Action::Malformed};
    const auto trustedStart = classic && !action ? body.size() - count : body.size();
    std::vector<Run> runs;
    bool unsupported = false;
    for (unsigned i = 0; i < count; ++i) {
        const auto kind = classic ? action : in.var32();
        const auto op = classic ? action : in.byte();
        if (!in.valid() || kind > 1 || op > 1 || (!classic && kind == op)) return {Action::Malformed};
        if (runs.empty() || (route.client <= 1001 && runs.back().action != static_cast<unsigned>(op)))
            runs.push_back({static_cast<unsigned>(op)});
        auto& run = runs.back();
        ++run.count;
        Writer entry(budget);
        if (route.client >= 2168) {
            entry.var32(op == 0 ? 1 : 0);
            entry.byte(static_cast<std::uint8_t>(op));
        }
        entry.append(in.take(16));
        if (!op) {
            const auto start = in.offset();
            in.var<std::uint64_t>();
            in.slice();
            in.slice();
            auto identity = in.since(start);
            auto playFab = route.host >= 2225 ? in.slice() : std::string_view{};
            const auto chat = in.slice();
            const auto platform = in.fixed32();
            const auto skinId = in.slice();
            if (route.host < 2225) playFab = in.slice();
            entry.append(identity);
            if (route.client >= 2225) entry.text(playFab);
            entry.text(chat);
            entry.fixed32(platform);
            entry.text(skinId);
            if (route.client < 2225) entry.text(playFab);
            bool trusted = classic && body[trustedStart + i] == 1;
            if (route.client <= 1001) {
                detail::P1001SkinWriter skin(entry, trusted, unsupported);
                if (classic) {
                    const auto begin = in.offset();
                    Writer discard(budget);
                    detail::P2168SkinWriter check(discard);
                    if (!skinTail(in, check, trusted)) return {Action::Malformed};
                    entry.append(in.since(begin));
                } else if (!detail::ReadRosterSkinTail(in, skin)) return {Action::Malformed};
                run.trust.push_back(static_cast<char>(trusted));
            } else {
                detail::P2168SkinWriter skin(entry);
                if (!(classic ? skinTail(in, skin, trusted) : detail::ReadRosterSkinTail(in, skin)))
                    return {Action::Malformed};
            }
        for (unsigned b = 0; b < 2; ++b) entry.byte(in.boolean());
        const auto subClient = in.boolean();
        if (route.client >= 649) entry.byte(subClient);
            auto color = in.take(4);
            if (!in.valid()) return {Action::Malformed};
            if (route.client >= 800) {
                if (classic == (route.client <= 1001)) entry.append(color);
                else for (auto it = color.rbegin(); it != color.rend(); ++it) entry.byte(*it);
            }
        }
        run.entries.append(entry.release());
    }
    if (in.offset() != trustedStart) return {Action::Malformed};
    while (in.remaining() && in.valid()) in.boolean();
    if (!in.finished() || budget.exceeded) return {Action::Malformed};
    if (unsupported) return {Action::Unsupported};
    if (runs.empty()) runs.push_back({0});
    std::vector<std::string> frames;
    for (auto& run : runs) {
        std::string encoded;
        if (route.client <= 1001) encoded.push_back(static_cast<char>(run.action));
        wire::appendVarUInt32(encoded, run.count);
        encoded.append(run.entries);
        encoded.append(run.trust);
        frames.push_back(Frame::encode(63, encoded));
    }
    Delivery last{Action::Replace, std::move(frames.back())};
    frames.pop_back();
    before.swap(frames);
    return last;
}

} // namespace magicstar::translation
