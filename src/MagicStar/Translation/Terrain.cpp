#include "MagicStar/Translation/Terrain.h"
#include "MagicStar/PacketAdapters/P944/P944ChunkDelivery.h"

namespace magicstar::translation {
using namespace packet_adapters;
namespace {
using namespace packet_adapters::detail;
constexpr std::uint32_t unlimited = 0xffffffffU;
constexpr std::uint32_t limited = 0xfffffffeU;

std::optional<P2225LevelChunkView> levelView(int host, std::string_view body) {
    if (host >= 2225) return ReadP2225LevelChunk(body);
    ChunkCursor in(body);
    P2225LevelChunkView view;
    for (unsigned i = 0; i < 3; ++i) in.Signed32();
    view.position = body.substr(0, in.Offset());
    view.count = in.Var32();
    if (host <= 1001) {
        if (view.count == limited || view.count == unlimited) {
            if (view.count == limited) {
                auto limit = in.Byte();
                if (in.Byte() || limit > 64) return {};
                view.limit = limit;
            } else view.limit = -1;
            view.count = 0;
        }
    } else if (in.Boolean()) view.limit = in.Signed32();
    view.cached = in.Boolean();
    if (host >= 2168 || view.cached) {
        const auto count = in.Var32();
        if (!in.Valid() || count > in.Remaining() / 8) return {};
        view.hashes = in.Take(static_cast<std::size_t>(count) * 8);
    }
    view.payload = in.Slice();
    if (!in.Finished() || view.count > 64 || (view.limit && (*view.limit < -1 || *view.limit > 64))) return {};
    return view;
}

struct PaletteWriter {
    Route route;
    const BlockMap& blocks;
    TranslationCache* cache;

    // Cache only the immutable v9 storage prefix. Coordinates, block entities,
    // biome bytes and all private session state stay outside the shared entry.
    bool append(const NetworkSubChunkView& view, std::string_view bytes, std::string& out) const {
        const auto storage = bytes.substr(0, view.consumedBytes());
        const auto pair = route.host * 4096 + route.client;
        if (cache) {
            if (auto hit = cache->find(pair, 174, storage)) return AppendChunkBytes(out, *hit->body);
        }
        std::string converted;
        if (!view.rewritePalettePrefix([&](std::uint32_t id) { return blocks.display(id); }, converted)) return false;
        if (!cache && out.empty()) {
            out.swap(converted);
            return out.size() <= kP2225ChunkBodyBudget;
        }
        if (!AppendChunkBytes(out, converted)) return false;
        if (cache) cache->remember(pair, 174, storage, {std::make_shared<const std::string>(std::move(converted)), {}});
        return true;
    }
};

Delivery level(const PaletteWriter& writer, std::string_view body) {
    const auto route = writer.route;
    const auto view = levelView(route.host, body);
    if (!view) return {Action::Malformed};
    if (view->cached || !view->hashes.empty() || (view->limit && view->count) ||
        (view->biome_update && route.client < 2225)) return {Action::Unsupported};
    std::string output;
    if (route.client <= 1001) P1001ChunkTarget::WriteLevelHeader(*view, output);
    else {
        output.append(view->position);
        wire::appendVarUInt32(output, view->count);
        output.push_back(static_cast<char>(view->limit.has_value()));
        if (view->limit) AppendChunkSigned(output, *view->limit);
        output.append(2, 0); // Uncached, no blob hashes.
    }
    auto remaining = view->payload;
    std::string mapped;
    for (unsigned i = 0; i < view->count; ++i) {
        auto storage = NetworkSubChunkView::readPrefix(remaining);
        if (!storage) return {Action::Malformed};
        if (!writer.append(*storage, remaining, mapped)) return {Action::Unsupported};
        remaining.remove_prefix(storage->consumedBytes());
    }
    if (view->count && remaining.empty()) return {Action::Malformed};
    wire::appendVarUInt32(output, static_cast<std::uint32_t>(mapped.size() + remaining.size()));
    if (!AppendChunkBytes(output, mapped) || !AppendChunkBytes(output, remaining)) return {Action::Unsupported};
    if (route.client >= 2225) output.push_back(static_cast<char>(view->biome_update));
    if (output.size() > kP2225ChunkBodyBudget) return {Action::Unsupported};
    if (output == body) return {Action::Pass};
    return Delivery::replace(58, output);
}

std::optional<P2225SubChunkEntryView> subEntry(ChunkCursor& in, int host) {
    if (host >= 2168) return ReadP2225SubChunkEntry(in, host);
    P2225SubChunkEntryView view;
    view.offsets = in.Take(3);
    view.result = in.Byte();
    if (!view.result || view.result > 6) return {};
    auto payload = in.Slice();
    if (!payload.empty()) view.payload = payload;
    for (auto& map : view.maps) {
        map.type = in.Byte();
        if (map.type > 4) return {};
        if (map.type == 1) {
            map.rows.emplace();
            for (auto& row : *map.rows) row = in.Take(16);
        }
    }
    if (!in.Valid()) return {};
    return view;
}

Delivery subChunks(const PaletteWriter& writer, std::string_view body) {
    const auto route = writer.route;
    ChunkCursor in(body);
    P2225SubChunkHeaderView header;
    std::string center;
    if (route.host >= 2168) header = ReadP2225SubChunkHeader(in);
    else {
        header.cached = in.Boolean();
        header.dimension = in.Signed32();
        for (unsigned i = 0; i < 3; ++i) AppendChunkFixed32(center, std::bit_cast<std::uint32_t>(in.Signed32()));
        header.center = center;
        const auto count = in.Take(4);
        if (!in.Valid()) return {Action::Malformed};
        header.count = wire::little32(count);
    }
    if (!in.Valid() || header.count > in.Remaining() / 7 || header.count > 4096) return {Action::Malformed};
    if (header.cached) return {Action::Unsupported};
    const auto centerY = std::bit_cast<std::int32_t>(wire::little32(header.center.substr(4, 4)));
    std::string output;
    output.reserve(body.size());
    if (route.client <= 1001) P1001ChunkTarget::WriteHeader(header, output);
    else UncachedVarintChunkEnvelope::WriteHeader(header, output);
    for (std::uint32_t i = 0; i < header.count; ++i) {
        auto entry = subEntry(in, route.host);
        if (!entry) return {Action::Malformed};
        if (entry->blob || !entry->result) return {Action::Unsupported};
        auto payload = entry->payload.value_or(std::string_view{});
        std::string mapped;
        if (entry->result == 1) {
            auto storage = NetworkSubChunkView::readPrefix(payload);
            auto y = static_cast<std::int8_t>(entry->offsets[1]);
            if (!storage || static_cast<std::int64_t>(centerY) + y != storage->absoluteY()) return {Action::Malformed};
            if (!writer.append(*storage, payload, mapped) ||
                !AppendChunkBytes(mapped, payload.substr(storage->consumedBytes()))) return {Action::Unsupported};
            payload = mapped;
        } else if (!payload.empty()) return {Action::Unsupported};
        if (route.client <= 1001 && P1001ChunkTarget::RejectionReasons(*entry)) return {Action::Unsupported};
        const bool written = route.client < 818 ? SingleHeightMapChunkTarget::WriteEntry(*entry, payload, output)
            : route.client <= 1001 ? P1001ChunkTarget::WriteEntry(*entry, payload, output)
            : route.client == 2168 ? P2168ChunkTarget::WriteEntry(*entry, payload, output)
            : P2193ChunkTarget::WriteEntry(*entry, payload, output);
        if (!written) return {Action::Unsupported};
    }
    if (!in.Finished()) return {Action::Malformed};
    if (output == body) return {Action::Pass};
    return Delivery::replace(174, output);
}
} // namespace

Action chunkRequest(Route route, std::string& bytes) {
    const auto packet = Frame::primary(bytes);
    if (!packet || bytes.size() > kP2225ChunkBodyBudget) return Action::Malformed;
    if (packet->id == 129) {
        if (packet->body.size() != 1 || static_cast<std::uint8_t>(packet->body[0]) > 1) return Action::Malformed;
        // A native blob hash never describes the projected palette.
        bytes.back() = 0;
        return Action::Replace;
    }
    if (packet->id == 135) return Action::Omit;
    if (packet->id != 175) return Action::Unsupported;
    detail::PacketCursor in(packet->body);
    const auto dimension = in.signed32();
    std::array<std::int32_t, 3> center;
    if (route.client <= 975) for (auto& axis : center) axis = in.signed32();
    const auto count = route.client <= 975 ? in.little32() : in.var32();
    if (!in.valid() || count > 4096) return Action::Malformed;
    const auto offsets = in.readBytes(static_cast<std::size_t>(count) * 3);
    if (route.client >= 1001) for (auto& axis : center) axis = std::bit_cast<std::int32_t>(in.little32());
    if (!in.finished()) return Action::Malformed;
    if ((route.client <= 975) == (route.host <= 975)) return Action::Pass;
    std::string result;
    detail::AppendChunkSigned(result, dimension);
    if (route.host <= 975) {
        for (auto axis : center) detail::AppendChunkSigned(result, axis);
        detail::AppendChunkFixed32(result, count);
        result.append(offsets);
    } else {
        wire::appendVarUInt32(result, count);
        result.append(offsets);
        for (auto axis : center) detail::AppendChunkFixed32(result, std::bit_cast<std::uint32_t>(axis));
    }
    bytes = Frame::encode(175, result);
    return Action::Replace;
}

Delivery terrain(Route route, Frame frame, const BlockMap& blocks, TranslationCache* cache) {
    if (frame.body.size() > kP2225ChunkBodyBudget) return {Action::Malformed};
    if (frame.id == 58) return level({route, blocks, cache}, frame.body);
    if (frame.id == 174) return subChunks({route, blocks, cache}, frame.body);
    std::string body;
    const auto project = [&](std::uint32_t id) { return blocks.display(id); };
    const auto status = route.client <= 924
        ? detail::ConvertBlockUpdate<detail::P924ChunkTarget>(frame.id, frame.body, body, project)
        : detail::ConvertBlockUpdate<detail::P1001ChunkTarget>(frame.id, frame.body, body, project);
    if (status != P2225ChunkConversionStatus::Converted)
        return {status == P2225ChunkConversionStatus::Malformed ? Action::Malformed : Action::Unsupported};
    if (body == frame.body) return {Action::Pass};
    return Delivery::replace(frame.id, body);
}
} // namespace magicstar::translation
