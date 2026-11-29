#ifndef MAGICSTAR_PACKET_ADAPTERS_P2168_ATTRIBUTE_LAYER_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2168_ATTRIBUTE_LAYER_H_

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/Common/PacketWire.h"
#include "MagicStar/PacketAdapters/P2225/P2225AttributeLayerReader.h"

namespace magicstar::packet_adapters {

enum class P2168AttributeLayerStatus {
  kConverted,
  kConvertedWithOmissions,
  kOmitted,
  kMalformed,
  kCapacityExceeded,
};

namespace detail {

enum class AttributeProjection { kWritten, kOmitted, kMalformed };

using ProjectLegacyEnvironmentAttribute = AttributeProjection (*)(
    std::uint32_t, std::string_view, std::string_view, std::string&);

inline void AppendLegacyEnvironmentAttribute(
    std::string_view name, std::string_view value, std::string& output) {
  output.append(name);
  output.push_back('\0');  // No starting operand.
  output.append(value);
  output.append(9, '\0');  // No ending operand or transition ticks.
  output.append("\x06linear");
  output.append(5, '\0');  // No local transition ticks or noise.
}

[[nodiscard]] inline AttributeProjection ProjectEnvironmentAttribute(
    const EnvironmentAttributeView& attribute, ProjectLegacyEnvironmentAttribute project,
    std::string& output) {
  auto value = attribute.from;
  if (attribute.kind != 0) {
    // The legacy record needs a current value and has no named clock. A
    // stable operand or settled unclocked transition can be sent as a constant.
    const bool settled_unclocked = attribute.kind == 1 && attribute.clock.empty() &&
                                   attribute.elapsed >= attribute.total;
    if (attribute.from != attribute.to && !settled_unclocked) {
      return AttributeProjection::kOmitted;
    }
    value = attribute.to;
  }
  return project(attribute.kind, attribute.name, value, output);
}

struct LegacyAttributeLayerWriter {
  LegacyAttributeLayerWriter(std::size_t body_size, ProjectLegacyEnvironmentAttribute project)
      : body_size(body_size), project(project) {}

  void beginPacket(std::string_view prefix) {
    converted.reserve(body_size);
    converted.append(prefix);
  }

  void beginAttributes(std::string_view name, std::string_view dimension_settings) {
    attributes.clear();
    written = 0;
    if (!name.empty()) {
      converted.append(name);
      converted.push_back('\0');  // The older layer also has a noise name.
      converted.append(dimension_settings);
    }
  }

  bool visitAttribute(const EnvironmentAttributeView& attribute) {
    switch (ProjectEnvironmentAttribute(attribute, project, attributes)) {
      case AttributeProjection::kWritten:
        ++written;
        return true;
      case AttributeProjection::kOmitted:
        ++omitted;
        return true;
      case AttributeProjection::kMalformed:
        return false;
    }
    return false;
  }

  void endAttributes() {
    wire::appendVarUInt32(converted, written);
    converted.append(attributes);
  }

  std::string converted;
  std::uint32_t written = 0;
  std::size_t omitted = 0;

 private:
  std::size_t body_size;
  ProjectLegacyEnvironmentAttribute project;
  std::string attributes;
};

[[nodiscard]] inline P2168AttributeLayerStatus
ProjectP2225AttributeLayer(std::string_view body,
                           ProjectLegacyEnvironmentAttribute project,
                           std::string& output) {
  using Status = P2168AttributeLayerStatus;
  using Error = AttributeLayerReadError;
  LegacyAttributeLayerWriter writer(body.size(), project);
  const auto layer = ReadAttributeLayer(body, AttributeOperandLayout::Fixed2225, writer);
  if (layer.error == Error::CapacityExceeded) return Status::kCapacityExceeded;
  if (layer.error != Error::None) return Status::kMalformed;
  if (layer.kind == 2 && writer.written == 0 && writer.omitted != 0) return Status::kOmitted;
  if (layer.kind == 1 || layer.kind == 3) writer.converted.assign(body);
  if (writer.converted.size() > kAttributeLayerBodyBudget) return Status::kCapacityExceeded;

  output.swap(writer.converted);
  return writer.omitted == 0 ? Status::kConverted : Status::kConvertedWithOmissions;
}

}  // namespace detail

[[nodiscard]] inline P2168AttributeLayerStatus
ConvertP2225AttributeLayerToP2168(std::string_view body, std::string& output) {
  return detail::ProjectP2225AttributeLayer(body,
      [](std::uint32_t, std::string_view name, std::string_view value, std::string& converted) {
        detail::AppendLegacyEnvironmentAttribute(name, value, converted);
        return detail::AttributeProjection::kWritten;
      }, output);
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2168_ATTRIBUTE_LAYER_H_
