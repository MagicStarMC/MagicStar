#include "MagicStar/Runtime/TranslationCache.h"

#include <atomic>
#include <limits>
#include <stdexcept>
#include <thread>
#include <vector>

namespace magicstar::tests {
namespace {

void require(bool condition, const char* message) {
  if (!condition) {
    throw std::runtime_error(message);
  }
}

TranslationCache::Value converted(std::string bytes) {
  return {std::make_shared<const std::string>(std::move(bytes)), {}};
}

} // namespace

void runTranslationCacheTests() {
  TranslationCache cache(128 * 1024);
  std::string source(256, 'a');
  const auto expected = source;
  const auto projection = converted("valid conversion");
  cache.remember(975, 174, source, projection);
  source[40] = 'b'; // This byte lies outside the sampled words.
  const auto hit = cache.find(975, 174, expected);
  require(hit && hit->body == projection.body, "cache hit did not share the immutable conversion");
  require(!cache.find(975, 174, source), "colliding source bypassed validation");
  require(!cache.find(975, 174, std::string_view(expected).substr(1)), "truncated source bypassed validation");
  require(!cache.find(924, 174, expected), "cache reused data from another protocol");
  require(!cache.find(975, 171, expected), "cache reused data from another packet");
  cache.remember(924, 174, expected, converted("different protocol"));
  cache.remember(975, 171, expected, converted("different packet"));
  const auto otherProtocol = cache.find(924, 174, expected);
  const auto otherPacket = cache.find(975, 171, expected);
  require(otherProtocol && *otherProtocol->body == "different protocol", "protocol-specific conversion missing");
  require(otherPacket && *otherPacket->body == "different packet", "packet-specific conversion missing");

  TranslationCache disabled(0);
  disabled.remember(975, 174, expected, projection);
  require(!disabled.find(975, 174, expected) && disabled.sizeBytes() == 0, "disabled cache retained data");
  TranslationCache bounded(4096);
  bounded.remember(975, 174, "original", converted("kept by sender"));
  const auto retained = bounded.find(975, 174, "original");
  require(retained.has_value(), "cache failed to insert an entry within the budget");
  bounded.remember(975, 174, "oversized metadata", projection, std::numeric_limits<std::size_t>::max());
  require(!bounded.find(975, 174, "oversized metadata"), "metadata budget overflow was accepted");
  std::string oversizedBody;
  oversizedBody.reserve(2048);
  oversizedBody = "small wire size";
  bounded.remember(975, 174, "oversized allocation", converted(std::move(oversizedBody)));
  require(!bounded.find(975, 174, "oversized allocation"), "converted body capacity was not budgeted");
  for (int i = 0; i < 256; ++i) {
    const auto packet = std::to_string(i);
    bounded.remember(975, 174, packet, converted(packet));
  }
  require(!bounded.find(975, 174, "original"), "FIFO failed to evict an old entry");
  require(*retained->body == "kept by sender", "eviction invalidated an in-flight conversion");
  require(bounded.sizeBytes() <= 4096 && bounded.entryCount() <= 8, "cache exceeded its shard budgets");

  constexpr std::size_t concurrentBudget = 8 * 1024 * 1024;
  TranslationCache concurrent(concurrentBudget);
  std::atomic<bool> intact = true;
  std::vector<std::jthread> callers;
  for (int worker = 0; worker < 4; ++worker) {
    callers.emplace_back([worker, &concurrent, &intact] {
      for (int i = 0; i < 1024; ++i) {
        const auto packet = std::to_string(worker) + ":" + std::to_string(i);
        concurrent.remember(944, 174, packet, converted(packet));
        const auto cached = concurrent.find(944, 174, packet);
        if (cached && *cached->body != packet) {
          intact = false;
        }
      }
    });
  }
  for (auto& caller : callers) {
    caller.join();
  }
  require(intact, "concurrent readers returned data for the wrong packet");
  require(concurrent.sizeBytes() <= concurrentBudget && concurrent.entryCount() <= 2048,
          "concurrent writes exceeded the cache limits");
}

} // namespace magicstar::tests
