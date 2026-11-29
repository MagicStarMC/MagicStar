#pragma once

#include "MagicStar/PacketAdapters/P2225/P2225PlayerAuthInput.h"
#include "MagicStar/PacketAdapters/Preview/PreviewWireModel.h"

#include <cstddef>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace magicstar::replay {

enum class WireModel { P2225, Preview2259 };

struct ReplayOperation {
    WireModel source;
    std::optional<WireModel> target;
};

inline ReplayOperation ReadOperation(std::string_view argument) {
    using Model = WireModel;
    if (argument == "inspect-2225") return {Model::P2225, std::nullopt};
    if (argument == "inspect-preview") return {Model::Preview2259, std::nullopt};
    if (argument == "project-to-preview") return {Model::P2225, Model::Preview2259};
    if (argument == "project-to-2225") return {Model::Preview2259, Model::P2225};
    throw std::runtime_error("unknown operation");
}

inline std::string_view ModelName(WireModel model) {
    return model == WireModel::P2225 ? "2225" : "2259-preview-assumption";
}

inline std::string ReadBody(const char* path, std::size_t budget, std::string_view packet) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("could not open " + std::string(packet) + " body");
    std::string body(budget + 1, '\0');
    input.read(body.data(), static_cast<std::streamsize>(body.size()));
    if (input.bad() || (input.fail() && !input.eof()))
        throw std::runtime_error("could not read " + std::string(packet) + " body");
    body.resize(static_cast<std::size_t>(input.gcount()));
    if (body.size() > budget)
        throw std::runtime_error(std::string(packet) + " body exceeds the replay budget");
    return body;
}

inline packet_adapters::preview_wire::WireModel ToWireModel(WireModel model) {
    using BodyModel = packet_adapters::preview_wire::WireModel;
    return model == WireModel::P2225 ? BodyModel::P2225 : BodyModel::P2259;
}

inline std::string Hex(std::string_view bytes) {
    constexpr std::string_view digits = "0123456789abcdef";
    std::string encoded;
    encoded.reserve(bytes.size() * 2);
    for (const unsigned char byte : bytes) {
        encoded.push_back(digits[byte >> 4]);
        encoded.push_back(digits[byte & 15]);
    }
    return encoded;
}

}  // namespace magicstar::replay
