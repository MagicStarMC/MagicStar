#include "MagicStar/Native/MixedBlockSubmission.h"
#include "MagicStar/PacketAdapters/P944/P944ChunkDelivery.h"
#include "MagicStar/PacketAdapters/P975/P975ChunkDelivery.h"
#include "MagicStar/PacketAdapters/P2168/P2168TerrainEgress.h"
#include "MagicStar/PacketAdapters/P2193/P2193InitialWorld.h"
#include "MagicStar/PacketAdapters/P2225/P2225BlockUpdateConversion.h"
#include "MagicStar/PacketAdapters/P2225/P2225SubChunkBody.h"
#include "MagicStar/Runtime/TranslationCache.h"

#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace magicstar::tests {
namespace {

using namespace packet_adapters;
using namespace std::string_literals;
using Status = P2225ChunkConversionStatus;

void require(bool condition, const char* message) {
  if (!condition) throw std::runtime_error(message);
}

void appendPaletteId(std::string& bytes, std::uint32_t id) {
  wire::appendVarUInt32(bytes, (id << 1) ^ (0U - (id >> 31)));
}

std::string uniformSubChunk(std::uint32_t id) {
  auto bytes = "\x09\x01\xfc\x01"s;
  appendPaletteId(bytes, id);
  return bytes;
}

std::string layeredSubChunk(std::uint32_t first, std::uint32_t second) {
  auto bytes = "\x09\x02\xfd\x03"s;
  bytes.append(512, static_cast<char>(0xaa));
  bytes.push_back('\x04');
  appendPaletteId(bytes, first);
  appendPaletteId(bytes, second);
  bytes.push_back('\x01');
  appendPaletteId(bytes, first);
  return bytes;
}

std::string levelChunk(std::uint32_t count, std::string_view payload) {
  auto bytes = "\x01\x04\x02"s;
  wire::appendVarUInt32(bytes, count);
  bytes.append(3, '\0');
  wire::appendVarUInt32(bytes, static_cast<std::uint32_t>(payload.size()));
  bytes.append(payload);
  bytes.push_back('\0');
  return bytes;
}

std::string subChunk(std::string_view storage) {
  auto bytes = "\0\x02"s;
  bytes.append(12, '\0');
  bytes += "\x01\0\0\0\x01\x01"s;
  wire::appendVarUInt32(bytes, static_cast<std::uint32_t>(storage.size()));
  bytes.append(storage);
  bytes.append(5, '\0');
  return bytes;
}

std::string blockUpdate(std::uint32_t packet, std::uint32_t block) {
  std::string bytes;
  if (packet == 172) bytes += "\x01\x04\x02\x01"s;
  bytes += "\x01\x04\x02"s;
  wire::appendVarUInt32(bytes, block);
  bytes.append(packet == 21 ? 2 : 4, '\0');
  return bytes;
}

void checkMixedBlockSubmission() {
  using native::MixedBlockSubmission;
  constexpr std::uint32_t runtime2225 = 0x00b73913U;
  constexpr std::uint32_t runtime2168 = 0xeaafaa3bU;
  constexpr std::uint64_t sequence2168 = 0x100000001ULL;
  constexpr std::uint64_t sequence2193 = sequence2168 + 1;

  const auto updateAt = [](std::uint32_t runtimeId, std::int32_t x = -129, std::int32_t y = -64,
                           std::int32_t z = 16384, std::uint32_t flags = 129, std::uint32_t layer = 1) {
    std::string bytes;
    for (const auto position : {x, y, z}) detail::AppendChunkSigned(bytes, position);
    for (const auto field : {runtimeId, flags, layer}) wire::appendVarUInt32(bytes, field);
    return bytes;
  };
  const auto input = updateAt(runtime2225);
  std::string projected2168;
  std::string projected2193;
  require(PrepareP2168TerrainEgress(21, input, projected2168) &&
              detail::ConvertBlockUpdate<detail::P2193ChunkTarget>(21, input, projected2193) == Status::Converted,
          "project the same UpdateBlock into both targets");

  for (const bool first2168 : {true, false}) {
    MixedBlockSubmission receipt;
    require(!receipt.complete(), "an empty broadcast should have no mixed submission");
    if (first2168) receipt.submitted2168(sequence2168, projected2168);
    else receipt.submitted2193(sequence2193, projected2193);
    require(!receipt.complete(), "one target submission should leave the broadcast incomplete");
    if (first2168) receipt.submitted2193(sequence2193, projected2193);
    else receipt.submitted2168(sequence2168, projected2168);
    require(receipt.complete() && receipt.p2168.sequence == sequence2168 && receipt.p2193.sequence == sequence2193 &&
                receipt.p2168.x == -129 && receipt.p2168.y == -64 && receipt.p2168.z == 16384 &&
                receipt.p2168.flags == 129 && receipt.p2168.layer == 1 &&
                receipt.p2168.runtimeId == runtime2168 && receipt.p2193.runtimeId == runtime2225,
            "both submission orders should retain the position and each projection's runtime ID");
  }

  for (const auto& different : {updateAt(runtime2225, -130), updateAt(runtime2225, -129, -63),
                               updateAt(runtime2225, -129, -64, 16385),
                               updateAt(runtime2225, -129, -64, 16384, 130),
                               updateAt(runtime2225, -129, -64, 16384, 129, 0)}) {
    MixedBlockSubmission receipt;
    receipt.submitted2168(sequence2168, projected2168);
    receipt.submitted2193(sequence2193, different);
    require(!receipt.complete(), "different position, flags or layer should prevent pairing");
  }

  for (const auto sequence : {std::uint64_t{0}, sequence2168}) {
    MixedBlockSubmission receipt;
    receipt.submitted2168(sequence2168, projected2168);
    receipt.submitted2193(sequence, projected2193);
    require(!receipt.complete(), "zero or reused sequence should prevent pairing");
    receipt.submitted2193(sequence2193, projected2193);
    require(!receipt.complete(), "a later submission should not repair an invalid sequence");
  }

  const auto trailing = projected2193 + '\0';
  const std::string_view truncated = std::string_view(projected2193).substr(0, projected2193.size() - 1);
  const std::string_view redundantVarUInt{"\x80\0", 2};
  for (const auto malformed : {std::string_view{}, truncated, std::string_view(trailing), redundantVarUInt}) {
    MixedBlockSubmission receipt;
    receipt.submitted2193(sequence2193, malformed);
    receipt.submitted2168(sequence2168, projected2168);
    require(!receipt.complete() && receipt.p2193.sequence == 0,
            "malformed and trailing UpdateBlock bytes should never yield a receipt");
    receipt.submitted2193(sequence2193 + 1, projected2193);
    require(!receipt.complete() && receipt.p2193.sequence == sequence2193 + 1,
            "a valid submission should populate its receipt without repairing an invalid pair");
  }

  MixedBlockSubmission outer;
  outer.submitted2168(sequence2168, projected2168);
  {
    MixedBlockSubmission inner;
    inner.submitted2193(sequence2193 + 1, updateAt(0, -130));
    inner.submitted2168(sequence2168 + 3, updateAt(runtime2168, -130));
    require(inner.complete() && inner.p2193.runtimeId == 0 && !outer.complete(),
            "nested broadcasts should pair their own submissions and accept runtime ID zero");
    inner.submitted2168(sequence2168 + 4, updateAt(0, -130));
    require(!inner.complete() && inner.p2168.runtimeId == runtime2168,
            "a repeated 2168 submission should invalidate the pair and retain the first receipt");
  }
  outer.submitted2193(sequence2193, projected2193);
  require(outer.complete(), "the outer broadcast should pair after an independent nested broadcast");
  outer.submitted2193(sequence2193 + 1, projected2193);
  require(!outer.complete() && outer.p2193.sequence == sequence2193,
          "a repeated 2193 submission should invalidate the pair and retain the first receipt");
}

void checkBlockProjectionIndex() {
  const auto check = [](const auto& rows, const auto& index) {
    for (const auto& row : rows)
      require(FindBlockProjectionRow(index, row.source) == &row, "indexed lookup must find the original row");
    for (std::uint32_t bucket = 0; bucket < 4096; ++bucket) {
      for (const auto id : {bucket << 20, (bucket << 20) | 0xfffffU})
        require(FindBlockProjectionRow(index, id) == FindBlockProjectionRow(rows, id),
                "indexed lookup must match binary search at both bucket boundaries");
    }
  };
  check(detail::kP944BlockProjectionRows, detail::kP944BlockProjectionIndex);
  check(detail::kP975BlockProjectionRows, detail::kP975BlockProjectionIndex);
  check(detail::kP2225BlockProjectionRows, detail::kP2225BlockProjectionIndex);
  check(detail::kP2168BlockProjectionRows, detail::kP2168BlockProjectionIndex);
}

void checkFourBitPaletteIndices() {
  // Exercise every possible pair of indices in each byte lane of the first
  // and final word. Other slots contain the largest valid index.
  for (unsigned count = 1; count <= 16; ++count) {
    auto storage = "\x09\x01\0\x09"s;
    const auto full = static_cast<char>((count - 1) * 0x11);
    storage.append(2048, full);
    wire::appendVarUInt32(storage, count << 1);
    storage.append(count, '\0');
    for (auto base : {0U, 2040U}) {
      for (unsigned lane = 0; lane < 8; ++lane) {
        auto& byte = storage[4 + base + lane];
        for (unsigned pair = 0; pair < 256; ++pair) {
          byte = static_cast<char>(pair);
          const bool valid = (pair & 15) < count && (pair >> 4) < count;
          require(NetworkSubChunkView::readPrefix(storage).has_value() == valid,
                  "validate low and high four-bit indices independently");
        }
        byte = full;
      }
    }
    const auto bytes = std::string_view(storage);
    require(!NetworkSubChunkView::readPrefix(bytes.substr(0, 4 + 2047)) &&
                !NetworkSubChunkView::readPrefix(bytes.substr(0, bytes.size() - 1)),
            "truncating the final word or palette must reject a four-bit storage");
  }
}

void checkPaletteTargetScratch() {
  constexpr unsigned bits = 5;
  constexpr unsigned per_word = 32 / bits;
  constexpr unsigned word_bytes = ((4096 + per_word - 1) / per_word) * 4;
  const auto subchunkFor = [](unsigned firstCount, unsigned secondCount, std::uint32_t targetOffset) {
    auto body = "\x09\x02\0"s;
    const auto appendLayer = [&](unsigned count, std::uint32_t firstId) {
      body.push_back('\x0b');
      body.append(word_bytes, '\0');
      wire::appendVarUInt32(body, count << 1);
      for (std::uint32_t index = 0; index < count; ++index)
        appendPaletteId(body, firstId + index + targetOffset);
    };
    appendLayer(firstCount, 40);
    appendLayer(secondCount, 200);
    body += "\x01\x02\0"s;
    return body;
  };
  for (const auto [first, second] : {std::pair{16U, 17U}, {17U, 16U}, {31U, 17U}, {17U, 31U}}) {
    auto output = subchunkFor(first, second, 0);
    const auto view = NetworkSubChunkView::readPrefix(output);
    require(view.has_value(), "parse the paired palette fixture");
    std::vector<std::uint32_t> visited;
    const auto map = [&](std::uint32_t id) -> std::optional<std::uint32_t> {
      visited.push_back(id);
      return id + 25;
    };
    require(view->rewritePalettes(map, output) && output == subchunkFor(first, second, 25),
            "preserve each layer and the native tail across local and larger palette storage");
    require(visited.size() == first + second, "map each palette entry once");
    for (std::uint32_t index = 0; index < visited.size(); ++index) {
      require(visited[index] == (index < first ? 40 + index : 200 + index - first),
              "preserve mapping order across layers and storage sizes");
    }
  }

  const auto original = subchunkFor(17, 16, 0);
  auto output = original;
  const auto view = NetworkSubChunkView::readPrefix(output);
  require(view.has_value(), "parse the aliased failure fixture");
  NetworkSubChunkRewriteDiagnostics diagnostics;
  const auto miss = [](std::uint32_t id) -> std::optional<std::uint32_t> {
    if (id == 200) return std::nullopt;
    return id + 25;
  };
  require(!view->rewritePalettes(miss, output, &diagnostics) && output == original &&
              diagnostics.failure == NetworkSubChunkRewriteFailure::MappingUnavailable &&
              diagnostics.layerIndex == 1 && diagnostics.paletteIndex == 0 && diagnostics.sourceId == 200 &&
              diagnostics.referencedVoxelCount == 4096,
          "local palette storage cannot hide a missing mapping in the second layer");
}

void checkLegacySubChunkEnvelope() {
  constexpr std::uint32_t air = 0xdbf44120U;
  // A three-bit layer with three entries. The last packed word has six voxels
  // followed by four unused slots, which may contain out-of-range indices.
  auto payload = "\x09\x01\xfc\x07"s;
  payload.append(409 * 4, '\0');
  detail::AppendChunkFixed32(payload, 7U << 18);
  payload.push_back('\x06');
  for (auto id : {air, air, air}) appendPaletteId(payload, id);

  const auto legacyEntry = [](std::string_view storage) {
    auto source = subChunk(storage);
    source[16] = static_cast<char>(-4);
    return source;
  };
  const auto canonical = legacyEntry(payload);
  const auto inspect = [](std::string_view body, std::string& out, std::uint32_t* reasons,
                          P2225ChunkDiagnostics* diag) {
    return detail::ConvertSubChunk<detail::P924ChunkTarget>(body, out, reasons, diag);
  };
  for (const auto convert : {+inspect, ConvertP2225SubChunkToP944, ConvertP2225SubChunkToP975,
                             ConvertP2225SubChunkToP1001}) {
    std::string output;
    require(convert(canonical, output, nullptr, nullptr) == Status::Converted &&
                validateUncachedSubChunkBody(output) == P1001ChunkDeliveryStatus::Uncached,
            "preserve the legacy wire layout and unused padding");

    auto wrongY = payload;
    ++wrongY[2];
    auto input = legacyEntry(wrongY);
    const auto saved = input;
    P2225ChunkDiagnostics diag;
    require(convert(input, input, nullptr, &diag) == Status::Malformed && input == saved &&
                diag.failure == P2225ChunkFailure::Malformed && diag.entryIndex == 0 &&
                diag.rewrite.failure == NetworkSubChunkRewriteFailure::None,
            "reject a legacy Y mismatch after projection without changing aliased output");
    std::uint32_t reasons = 0;
    input[0] = '\1';
    require(convert(input, output, &reasons, &diag) == Status::Unsupported && reasons == 1 &&
                diag.failure == P2225ChunkFailure::UnsupportedEnvelope,
            "unsupported envelope must still take precedence over a Y mismatch");

    auto badIndex = payload;
    std::string word;
    detail::AppendChunkFixed32(word, (7U << 15) | (7U << 18));
    badIndex.replace(4 + 409 * 4, 4, word);
    const auto invalid = legacyEntry(badIndex);
    require(convert(invalid, output, nullptr, &diag) == Status::Malformed &&
                diag.rewrite.inputBytes == 0,
            "reject an invalid index in the last live voxel before projection");
  }
}

void checkLegacyLevelChunkEnvelope() {
  const auto legacy = [](unsigned count, const std::string& payload) {
    auto expected = "\x01\x04\x02"s;
    wire::appendVarUInt32(expected, count);
    expected.push_back('\0');
    wire::appendVarUInt32(expected, static_cast<std::uint32_t>(payload.size()));
    return expected + payload;
  };
  unsigned cases = 0;
  const auto first = uniformSubChunk(0xdbf44120U);
  auto second = first;
  second[2] = static_cast<char>(-3);
  for (const unsigned count : {0U, 1U, 2U}) {
    const auto blocks = count == 0 ? std::string{} : count == 1 ? first : first + second;
    for (const std::size_t size : {127U, 128U}) {
      const std::string tail(size - blocks.size(), '\x7e');
      const auto source = levelChunk(count, blocks + tail);
      const auto expected = legacy(count, blocks + tail);
      const auto check = [&](auto convert) {
        auto output = source;
        require(convert(output, output) == Status::Converted &&
                    validateUncachedLevelChunkBody(output) == P1001ChunkDeliveryStatus::Uncached &&
                    output == expected,
                "legacy LevelChunk must encode the target header and preserve the biome tail");
        ++cases;
      };
      for (const int protocol : kP121SupportedProtocols) {
        check([protocol](std::string_view input, std::string& output) {
          return ConvertP2225LevelChunkToP121(protocol, input, output);
        });
      }
      check(ConvertP2225LevelChunkToP924);
      check(ConvertP2225LevelChunkToP944);
      check(ConvertP2225LevelChunkToP975);
    }
  }
  require(cases == 114, "exercise all legacy LevelChunk targets and both length widths");
  const auto remap = [&](std::uint32_t from, std::uint32_t to, std::size_t size) {
    const auto storage = uniformSubChunk(from);
    const std::string tail(size - storage.size(), '\x7e');
    const auto expected = legacy(1, uniformSubChunk(to) + tail);
    for (auto convert : {ConvertP2225LevelChunkToP924, ConvertP2225LevelChunkToP944, ConvertP2225LevelChunkToP975}) {
      auto frame = levelChunk(1, storage + tail);
      require(convert(frame, frame) == Status::Converted && frame == expected,
              "legacy length and palette must reflect the mapped storage across a VarUInt boundary");
    }
  };
  for (const std::size_t boundary : {128U, 16384U}) {
    remap(0x0012287bU, 0xe31b2e5cU, boundary - 1);
    remap(0xa1c6a004U, 0x07bf7ea2U, boundary);
  }

  // Four expanding palettes add one more byte than the legacy envelope saves.
  std::string payload;
  for (int y = -4; y < 0; ++y) {
    auto storage = uniformSubChunk(0x0012287bU);
    storage[2] = static_cast<char>(y);
    payload += storage;
  }
  payload.resize(kP2225ChunkBodyBudget - 12, '\0');
  auto frame = levelChunk(4, payload);
  require(ConvertP2225LevelChunkToP944(frame, frame) == Status::TooLarge && frame == levelChunk(4, payload),
          "oversized legacy output must not overwrite its input");
  payload.pop_back();
  frame = levelChunk(4, payload);
  require(ConvertP2225LevelChunkToP944(frame, frame) == Status::Converted &&
              frame.size() == kP2225ChunkBodyBudget &&
              validateUncachedLevelChunkBody(frame) == P1001ChunkDeliveryStatus::Uncached,
          "legacy target header must permit the exact byte budget");
}

void checkCachedTerrainProjection() {
  const auto storage = uniformSubChunk(0xdbf44120U);
  auto subchunk = subChunk(storage);
  subchunk[16] = static_cast<char>(-4);
  const auto level = levelChunk(1, storage + "\x01\x02\0"s);
  TranslationCache cache(128 * 1024);
  const auto project = [](TranslationCacheAccess access, auto convert) -> std::optional<std::string> {
    if (const auto hit = access.find()) return *hit;
    std::string translated;
    if (convert(access.source, translated) != Status::Converted) return std::nullopt;
    if (const auto retained = access.remember(translated)) return *retained;
    return translated;
  };
  const auto check = [&](int protocol, std::uint32_t id, std::string_view source, auto convert) {
    const TranslationCacheAccess direct{nullptr, protocol, id, source};
    const TranslationCacheAccess cached{&cache, protocol, id, source};
    const auto expected = project(direct, convert);
    require(expected && !cached.find(), "new terrain packet must be converted before caching");
    if (id == 58)
      require(validateUncachedLevelChunkBody(*expected) == P1001ChunkDeliveryStatus::Uncached,
              "cached and direct LevelChunk bodies must also match the client grammar");
    require(project(cached, convert) == expected, "cold cache changed terrain wire bytes");
    require(cached.find() && project(cached, convert) == expected, "hot cache changed terrain wire bytes");

    const auto truncated = source.substr(0, source.size() - 1);
    const TranslationCacheAccess invalid{&cache, protocol, id, truncated};
    require(!project(invalid, convert) && !invalid.find(), "truncated terrain bypassed conversion validation");
  };
  check(924, 58, level, ConvertP2225LevelChunkToP924);
  check(944, 58, level, ConvertP2225LevelChunkToP944);
  check(975, 58, level, ConvertP2225LevelChunkToP975);
  check(924, 174, subchunk, ConvertP2225SubChunkToP924);
  check(944, 174, subchunk, [](auto input, auto& output) { return ConvertP2225SubChunkToP944(input, output); });
  check(975, 174, subchunk, [](auto input, auto& output) { return ConvertP2225SubChunkToP975(input, output); });
}

void checkSubChunkLookupBody() {
  const auto terrain = uniformSubChunk(0xdbf44120U);
  std::string rows(256, '\0');
  for (std::size_t i = 0; i < rows.size(); ++i) rows[i] = static_cast<char>(i);
  detail::P2225SubChunkStorage entry{{4, -3, 7}, terrain, {{{1, rows}, {4, {}}}}};
  std::string source;
  require(detail::WriteP2225SubChunkLookupBody(-2, {-33, -1, 42}, {&entry, 1}, source),
          "uncached success with optional map must use the source grammar");
  detail::ChunkCursor cursor(source);
  const auto header = detail::ReadP2225SubChunkHeader(cursor);
  const auto decoded = detail::ReadP2225SubChunkEntry(cursor);
  require(!header.cached && header.dimension == -2 && header.count == 1 &&
              header.center == "\xdf\xff\xff\xff\xff\xff\xff\xff\x2a\x00\x00\x00"s &&
              decoded && cursor.Finished() && decoded->offsets == "\4\xfd\7"s &&
              decoded->result == 1 && decoded->payload == terrain && !decoded->blob &&
              decoded->maps[0].type == 1 && decoded->maps[0].rows &&
              decoded->maps[1].type == 4 && !decoded->maps[1].rows,
          "shortcut must preserve every native source field");
  for (std::size_t r = 0; r < 16; ++r)
    require((*decoded->maps[0].rows)[r] == std::string_view(rows).substr(r * 16, 16),
            "height map row boundaries and signed bytes must match the cable");

  TranslationCache cache(128 * 1024);
  std::string target;
  require(ConvertP2225SubChunkToP924(source, target) == Status::Converted,
          "lookup source still needs an authoritative projection before admission");
  require(TranslationCacheAccess{&cache, 924, 174, source}.remember(target) != nullptr,
          "admit only the successful fixture");
  auto changed = terrain;
  changed[2] = '\0';
  entry.terrain = changed;
  std::string different;
  require(detail::WriteP2225SubChunkLookupBody(-2, {-33, -1, 42}, {&entry, 1}, different) &&
              !TranslationCacheAccess{&cache, 924, 174, different}.find() &&
              ConvertP2225SubChunkToP924(different, target) == Status::Malformed,
          "a same-length change in terrain must never hit a previously validated body");
  entry.maps[0].rows.remove_suffix(1);
  require(!detail::WriteP2225SubChunkLookupBody(-2, {-33, -1, 42}, {&entry, 1}, source) &&
              TranslationCacheAccess{&cache, 924, 174, source}.find(),
          "unknown shapes use the original writer without changing the lookup buffer");
}

}  // namespace

void runTerrainChunkDeliveryTests() {
  checkBlockProjectionIndex();
  checkFourBitPaletteIndices();
  checkPaletteTargetScratch();
  checkLegacySubChunkEnvelope();
  checkLegacyLevelChunkEnvelope();
  checkCachedTerrainProjection();
  checkSubChunkLookupBody();
  checkMixedBlockSubmission();
  constexpr std::uint32_t source = 0x0012287bU;
  constexpr std::uint32_t other_source = 0x00b73913U;
  constexpr std::uint32_t target = 0xe31b2e5cU;
  constexpr std::uint32_t other_target_2168 = 0xeaafaa3bU;
  auto tail = "\x01\x02\xff\x00\x0a\x00\x00"s;
  auto inline_body = levelChunk(2, uniformSubChunk(source) +
                                     layeredSubChunk(source, other_source) + tail);

  std::string converted;
  require(PrepareP2168TerrainEgress(58, inline_body, converted),
          "2168 terrain should convert both inline storages");
  auto expected = levelChunk(2, uniformSubChunk(target) +
                                    layeredSubChunk(target, other_target_2168) + tail);
  expected.pop_back();
  require(converted == expected, "2168 should preserve packed voxels, Y and one tail");

  auto aliased = inline_body;
  require(ConvertP2225LevelChunkToP2193(aliased, aliased) == Status::Converted,
          "2193 should convert inline terrain in place");
  expected = levelChunk(2, uniformSubChunk(target) +
                               layeredSubChunk(target, other_source) + tail);
  expected.pop_back();
  require(aliased == expected, "2193 should use its own mapping for inline terrain");

  const auto checkLengthWidth = [&](std::uint32_t from, std::uint32_t to,
                                    std::size_t payloadSize) {
    const auto sourceStorage = uniformSubChunk(from);
    auto widthTail = tail;
    widthTail.resize(payloadSize - sourceStorage.size(), '\x7e');
    const auto frame = levelChunk(1, sourceStorage + widthTail);
    auto expectedFrame = levelChunk(1, uniformSubChunk(to) + widthTail);
    expectedFrame.pop_back();
    for (const auto convert : {ConvertP2225LevelChunkToP2168, ConvertP2225LevelChunkToP2193}) {
      auto output = frame;
      require(convert(output, output) == Status::Converted && output == expectedFrame,
              "inline terrain should rewrite the length across a VarUInt boundary and preserve the tail");
    }
  };
  constexpr std::uint32_t shrinkingSource = 0xa1c6a004U;
  constexpr std::uint32_t shrinkingTarget = 0x07bf7ea2U;
  for (std::size_t boundary : {128U, 16384U}) {
    checkLengthWidth(source, target, boundary - 1);
    checkLengthWidth(shrinkingSource, shrinkingTarget, boundary);
  }

  const auto source_subchunk = subChunk(uniformSubChunk(source) + tail);
  const auto target_subchunk = subChunk(uniformSubChunk(target) + tail);
  require(PrepareP2168TerrainEgress(174, source_subchunk, converted) &&
              converted == target_subchunk &&
              ConvertP2225SubChunkToP2193(source_subchunk, converted) == Status::Converted &&
              converted == target_subchunk,
          "inline and requested terrain should map the same block");

  for (const auto packet : {21U, 110U, 172U}) {
    const auto delta = blockUpdate(packet, other_source);
    require(PrepareP2168TerrainEgress(packet, delta, converted) &&
                converted == blockUpdate(packet, other_target_2168) &&
                detail::ConvertBlockUpdate<detail::P2193ChunkTarget>(packet, delta, converted) ==
                    Status::Converted && converted == delta,
            "incremental updates should agree with each target's inline palette");
  }

  auto request_mode = levelChunk(0, tail);
  auto legacy_request = request_mode;
  legacy_request.pop_back();
  require(PrepareP2168TerrainEgress(58, request_mode, converted) &&
              converted == legacy_request &&
              ConvertP2225LevelChunkToP2193(request_mode, converted) == Status::Converted &&
              converted == legacy_request,
          "request-mode LevelChunk bytes should be preserved");

  auto dimensions = "\x01\x09" "overworld" "\x7f\x80\x06"s;
  dimensions.append(21, '\0');
  auto target_dimensions = "\x01\x09" "overworld" "\x80\x05\x7f"s;
  target_dimensions.append(18, '\0');
  require(PrepareP2168TerrainEgress(180, dimensions, converted) &&
              converted == target_dimensions,
          "2168 dimension data should preserve the projected height interval");
  auto aliased_dimensions = dimensions;
  require(convertP2225DimensionDataToP2168(aliased_dimensions, aliased_dimensions) ==
              DimensionData2168Status::Converted && aliased_dimensions == target_dimensions,
          "2168 dimension projection should support aliased output");

  auto many_dimensions = "\x81\x02"s;
  auto many_target_dimensions = many_dimensions;
  for (unsigned index = 0; index < 257; ++index) {
    many_dimensions.append(dimensions, 1, std::string::npos);
    many_target_dimensions.append(dimensions, 1, dimensions.size() - 3);
  }
  require(convertP2225DimensionDataToP2168(many_dimensions, converted) ==
              DimensionData2168Status::Malformed && converted == target_dimensions &&
              ConvertP2225DimensionDataToP2193(many_dimensions, many_dimensions) ==
                  P2193DimensionDataStatus::Converted && many_dimensions == many_target_dimensions,
          "2168 caps dimension definitions at 256 and 2193 preserves the larger list");

  dimensions.back() = '\x01';
  require(!PrepareP2168TerrainEgress(180, dimensions, converted) &&
              !PrepareP2168TerrainEgress(136, request_mode, converted) &&
              converted == target_dimensions,
          "unsupported dimension settings and unrouted cache bodies should retain the output");
  auto malformed_dimensions = dimensions + '\0';
  const auto malformed_dimensions_input = malformed_dimensions;
  require(convertP2225DimensionDataToP2168(malformed_dimensions, malformed_dimensions) ==
              DimensionData2168Status::Malformed &&
              ConvertP2225DimensionDataToP2193(malformed_dimensions, malformed_dimensions) ==
                  P2193DimensionDataStatus::Malformed && malformed_dimensions == malformed_dimensions_input,
          "a malformed dimension tail takes precedence over unsupported clouds and leaves aliased output intact");

  const auto truncated_storage = levelChunk(2, uniformSubChunk(source) + "\x09\x01"s);
  const auto missing_tail = levelChunk(1, uniformSubChunk(source));
  const auto unknown = levelChunk(1, uniformSubChunk(0xffffffffU) + tail);
  auto cached = inline_body;
  cached[5] = '\x01';
  auto biome_update = inline_body;
  biome_update.back() = '\x01';
  converted = "original";
  require(ConvertP2225LevelChunkToP1001(inline_body, converted) == Status::Unsupported &&
              ConvertP2225LevelChunkToP2168(truncated_storage, converted) == Status::Malformed &&
              ConvertP2225LevelChunkToP2193(missing_tail, converted) == Status::Malformed &&
              ConvertP2225LevelChunkToP2168(unknown, converted) == Status::Unsupported &&
              ConvertP2225LevelChunkToP2193(unknown, converted) == Status::Unsupported &&
              ConvertP2225LevelChunkToP2168(cached, converted) == Status::Unsupported &&
              ConvertP2225LevelChunkToP2193(biome_update, converted) == Status::Unsupported &&
              converted == "original",
          "inline conversion should reject invalid terrain and retain the previous output");

  auto growing_payload = uniformSubChunk(source) + uniformSubChunk(source);
  // At this size the source envelope is seven header bytes, four length bytes and the final flag.
  growing_payload.resize(kP2225ChunkBodyBudget - 12, '\0');
  auto output_over_budget = levelChunk(2, growing_payload);
  require(output_over_budget.size() == kP2225ChunkBodyBudget &&
              ConvertP2225LevelChunkToP2168(output_over_budget, converted) == Status::TooLarge &&
              converted == "original",
          "inline palette growth must obey the aggregate output budget");
  growing_payload.pop_back();
  auto output_at_budget = levelChunk(2, growing_payload);
  require(ConvertP2225LevelChunkToP2193(output_at_budget, output_at_budget) == Status::Converted &&
              output_at_budget.size() == kP2225ChunkBodyBudget,
          "inline terrain should accept the exact framed budget");
}

}  // namespace magicstar::tests
