#pragma once

#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace magicstar::native {

enum class TerrainProjectionTarget { P2168, P2193 };

// Only the other target can consume the source, once within this broadcast.
// A failed projection after taking it can retry through the native serializer.
class BroadcastTerrainSource {
public:
    void Remember(TerrainProjectionTarget producer, std::string&& bytes) {
        if (producer_) return;
        bytes_.emplace(std::move(bytes));
        producer_ = producer;
    }

    [[nodiscard]] std::optional<std::string> Take(TerrainProjectionTarget target) {
        if (producer_ == target) return std::nullopt;
        return std::exchange(bytes_, std::nullopt);
    }

private:
    std::optional<TerrainProjectionTarget> producer_;
    std::optional<std::string> bytes_;
};

struct BroadcastTerrainReuse {
    std::shared_ptr<const std::string>* projected = nullptr;
    BroadcastTerrainSource* source = nullptr;
};

} // namespace magicstar::native
