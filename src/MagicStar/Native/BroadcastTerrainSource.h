#pragma once

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace magicstar::native {

class MixedBlockSubmission;
enum class TerrainProjectionTarget { P2168, P2193 };

// Only the other target can consume the source, once within this broadcast.
// A failed projection after taking it can retry through the native serializer.
class BroadcastTerrainSource {
    friend struct BroadcastTerrainReuse;

    void Remember(TerrainProjectionTarget producer, std::string&& bytes) {
        if (producer_) return;
        bytes_.emplace(std::move(bytes));
        producer_ = producer;
    }

    [[nodiscard]] std::optional<std::string> Take(TerrainProjectionTarget target) {
        if (producer_ == target) return std::nullopt;
        return std::exchange(bytes_, std::nullopt);
    }

    std::optional<TerrainProjectionTarget> producer_;
    std::optional<std::string> bytes_;
};

struct BroadcastTerrainReuse {
    BroadcastTerrainReuse() = default;
    BroadcastTerrainReuse(
        TerrainProjectionTarget target, std::shared_ptr<const std::string>* projected, BroadcastTerrainSource* source,
        MixedBlockSubmission* blockSubmission = nullptr
    ) noexcept : target_(target), projected_(projected), source_(source), blockSubmission_(blockSubmission) {}

    [[nodiscard]] MixedBlockSubmission* BlockSubmission() const noexcept { return blockSubmission_; }

    [[nodiscard]] std::shared_ptr<const std::string> CachedProjection() const noexcept {
        return projected_ ? *projected_ : nullptr;
    }

    [[nodiscard]] bool HasSharedSource() const noexcept { return source_ != nullptr; }

    template <typename ReadNative, typename Project>
    bool ProjectSource(ReadNative&& readNative, Project&& project) const {
        if (auto shared = source_ ? source_->Take(target_) : std::nullopt) {
            return project(std::string_view(*shared));
        }
        auto& body = readNative();
        const bool converted = project(std::string_view(body));
        if (converted && source_) source_->Remember(target_, std::move(body));
        return converted;
    }

    [[nodiscard]] std::shared_ptr<const std::string> ShareProjection(std::string& body) const {
        if (!projected_) return {};
        *projected_ = std::make_shared<const std::string>(std::move(body));
        return *projected_;
    }

private:
    TerrainProjectionTarget target_ = TerrainProjectionTarget::P2168;
    std::shared_ptr<const std::string>* projected_ = nullptr;
    BroadcastTerrainSource* source_ = nullptr;
    MixedBlockSubmission* blockSubmission_ = nullptr;
};

} // namespace magicstar::native
