#include "MagicStar/PacketAdapters/p2168_terrain_egress.h"
#include "MagicStar/PacketAdapters/p2193_initial_world.h"
#include "MagicStar/PacketAdapters/p2225_block_updates.h"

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

}  // namespace

void runTerrainChunkDeliveryTests() {
  checkPaletteTargetScratch();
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
