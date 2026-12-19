// SDK-free: clang++ -std=c++20 -O2 -DNDEBUG -Isrc tests/bench/BlockProjection.cpp -o project-bench.exe
// Both columns use the same SubChunk parser. To compare parser changes too,
// build a second copy with -I<previous checkout>/src in front of -Isrc and
// compare the right-hand columns. Times are diagnostics, not CI thresholds.
#include "MagicStar/PacketAdapters/P944/P944Registry.h"
#include "MagicStar/PacketAdapters/P975/P975ChunkDelivery.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace magicstar::packet_adapters;
using Id = std::uint32_t;
using namespace std::string_literals;

// Passing the raw array exercises the original binary search, not the index.
template <class Rows, class Aliases, class Strict, class Terrain>
void Verify(const char* label, const Rows& rows, const Aliases& aliases,
            Strict strict, Terrain terrain, bool residualStone = false) {
  std::size_t checked = 0;
  auto compare = [&](Id id) {
    auto expected = ProjectTerrainBlock(rows, aliases, id);
    if (!expected && residualStone && FindBlockProjectionRow(rows, id)) expected = 0x80310e21U;
    if (strict(id) != ProjectBlockNetworkId(rows, id) || terrain(id) != expected)
      throw std::runtime_error(std::string(label) + " projection mismatch at " + std::to_string(id));
    ++checked;
  };
  for (const auto& row : rows) {
    compare(row.source);
    compare(row.source - 1);
    compare(row.source + 1);
  }
  for (Id i = 0; i < 4096; ++i) {
    compare(i << 20);
    compare((i << 20) | 0xfffffU);
  }
  std::mt19937 random(0xb10c);
  for (unsigned i = 0; i < 65536; ++i) compare(random());
  std::cout << label << ": " << checked << " strict + terrain checks passed\n";
}

template <class Before, class After>
void Measure(const char* label, std::size_t operations, Before before, After after) {
  using Clock = std::chrono::steady_clock;
  const auto expected = before();
  auto sample = [&](auto work) {
    const auto start = Clock::now();
    const auto value = work();
    const auto elapsed = std::chrono::duration<double, std::nano>(Clock::now() - start);
    if (value != expected) throw std::runtime_error("benchmark result mismatch");
    return elapsed.count() / static_cast<double>(operations);
  };
  std::array<double, 9> old{}, current{};
  if (after() != expected) throw std::runtime_error("warmup mismatch");
  for (unsigned i = 0; i < old.size(); ++i) {
    if (i % 2 == 0) old[i] = sample(before);
    current[i] = sample(after);
    if (i % 2 != 0) old[i] = sample(before);
  }
  std::sort(old.begin(), old.end());
  std::sort(current.begin(), current.end());
  std::cout << label << ": " << old[4] << " -> " << current[4] << " ns/op, "
            << old[4] / current[4] << "x (digest " << expected << ")\n";
}

std::optional<Id> Original(Id id) {
  return ProjectTerrainBlock(detail::kP2168BlockProjectionRows, detail::kP2168TerrainAliasRows, id);
}

void MeasureLookups(const char* name, const std::vector<Id>& ids) {
  constexpr int repeats = 8;
  auto batch = [&](auto project) {
    std::uint64_t total = 0;
    for (int j = 0; j < repeats; ++j)
      for (auto id : ids) total += project(id).value_or(0);
    return total;
  };
  Measure(name, ids.size() * repeats, [&] { return batch(Original); },
          [&] { return batch(ProjectP2225TerrainBlockToP2168); });
}

void VerifyByteIndices() {
  for (unsigned count = 1; count <= 256; ++count) {
    auto storage = "\x09\x01\0\x11"s;
    storage.append(4096, static_cast<char>(count - 1));
    wire::appendVarUInt32(storage, count << 1);
    storage.append(count, '\0');
    if (!NetworkSubChunkView::readPrefix(storage))
      throw std::runtime_error("valid byte index rejected");
    if (count == 256) continue;
    for (unsigned position : {0U, 15U, 16U, 2048U, 4095U}) {
      for (unsigned invalid : {count, 255U}) {
        storage[4 + position] = static_cast<char>(invalid);
        if (NetworkSubChunkView::readPrefix(storage))
          throw std::runtime_error("out-of-range byte index accepted");
      }
      storage[4 + position] = static_cast<char>(count - 1);
    }
  }
}

// One v9 storage per uncached packet. Fill each voxel index with a
// valid entry so validation, parsing, palette rewriting and framing all run.
void MeasureSubChunks(const char* name, unsigned count, const std::vector<Id>& palette) {
  std::vector<std::string> input(512);
  std::size_t next = 0;
  for (auto& bytes : input) {
    auto storage = "\x09\x01\0"s;
    storage.push_back(count == 1 ? 1 : count <= 16 ? 9 : 17);
    if (count > 1) {
      if (count <= 16) {
        for (unsigned i = 0; i < 4096; i += 2)
          storage.push_back(static_cast<char>((i % count) | (((i + 1) % count) << 4)));
      } else {
        for (unsigned i = 0; i < 4096; ++i)
          storage.push_back(static_cast<char>(i % count));
      }
      wire::appendVarUInt32(storage, count << 1);
    }
    for (unsigned i = 0; i < count; ++i) {
      const auto id = palette[next++ % palette.size()];
      wire::appendVarUInt32(storage, (id << 1) ^ (0U - (id >> 31)));
    }
    bytes = "\0\x02"s;
    bytes.append(12, '\0');
    bytes += "\x01\0\0\0\x01\x01"s;
    wire::appendVarUInt32(bytes, static_cast<Id>(storage.size()));
    bytes += storage;
    bytes.append(5, '\0');
  }
  auto before = [](const std::string& body, std::string& out) {
    return detail::ConvertSubChunk<detail::P2168ChunkTarget>(body, out, nullptr, nullptr, Original);
  };
  auto after = [](const std::string& body, std::string& out) {
    return ConvertP2225SubChunkToP2168(body, out);
  };
  std::uint64_t wireDigest = 14695981039346656037ULL;
  for (const auto& body : input) {
    std::string a, b;
    if (before(body, a) != P2225ChunkConversionStatus::Converted ||
        after(body, b) != P2225ChunkConversionStatus::Converted || a != b)
      throw std::runtime_error("SubChunk bytes differ or failed to convert");
    for (unsigned char byte : b) wireDigest = (wireDigest ^ byte) * 1099511628211ULL;
  }
  std::cout << "wire=" << wireDigest << " ";
  constexpr int repeats = 12;
  auto batch = [&](auto convert) {
    std::string out;
    std::uint64_t total = 0;
    for (int j = 0; j < repeats; ++j) {
      for (const auto& body : input) {
        if (convert(body, out) != P2225ChunkConversionStatus::Converted)
          throw std::runtime_error("SubChunk conversion failed");
        total += out.size() + static_cast<unsigned char>(out[out.size() - 6]);
      }
    }
    return total;
  };
  Measure(name, input.size() * repeats, [&] { return batch(before); }, [&] { return batch(after); });
}
}  // namespace

int main() {
  using namespace magicstar::packet_adapters;
  VerifyByteIndices();
  Verify("944", detail::kP944BlockProjectionRows, detail::kP944TerrainAliases,
         ProjectP2225BlockToP944, ProjectP2225TerrainToP944, true);
  Verify("975", detail::kP975BlockProjectionRows, detail::kP975TerrainAliasRows,
         ProjectP2225BlockNetworkIdToP975, ProjectP2225TerrainBlockToP975);
  Verify("1001", detail::kP2225BlockProjectionRows, detail::kP2225TerrainAliasRows,
         projectP2225BlockNetworkIdToP1001, projectP2225TerrainBlockToP1001);
  Verify("2168", detail::kP2168BlockProjectionRows, detail::kP2168TerrainAliasRows,
         ProjectP2225BlockNetworkIdToP2168, ProjectP2225TerrainBlockToP2168);
  std::mt19937 random(0xb10c);
  std::vector<Id> shuffled, hot;
  for (const auto& row : detail::kP2168BlockProjectionRows) shuffled.push_back(row.source);
  std::shuffle(shuffled.begin(), shuffled.end(), random);
  for (std::size_t i = 0; i < shuffled.size(); ++i) hot.push_back(shuffled[random() % 16]);
  std::cout << "Median of 9 samples, binary search -> current projection (same parser)\n";
  std::cout << std::fixed << std::setprecision(2);
  MeasureLookups("2168 / shuffled IDs", shuffled);
  MeasureLookups("2168 / 16 hot IDs", hot);
  MeasureSubChunks("2168 / uniform air", 1, {0xdbf44120U});
  MeasureSubChunks("2168 / 9 entries, hot IDs", 9, hot);
  MeasureSubChunks("2168 / 16 entries, shuffled IDs", 16, shuffled);
  MeasureSubChunks("2168 / 65 entries, hot IDs", 65, hot);
  MeasureSubChunks("2168 / 193 entries, shuffled IDs", 193, shuffled);
}
