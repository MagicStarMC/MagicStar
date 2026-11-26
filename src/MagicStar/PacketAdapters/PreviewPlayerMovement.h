#pragma once

#include "MagicStar/PacketAdapters/P2225PlayerAuthInput.h"
#include "MagicStar/PacketAdapters/PreviewWireModel.h"

#include <stdexcept>
#include <string>
#include <string_view>

namespace magicstar::packet_adapters::preview_ingress {

using preview_wire::WireModel;

enum class BodyDisposition { Accepted, InvalidBody, CannotRepresent, CapacityExceeded };

struct BodyCheck {
    BodyDisposition disposition = BodyDisposition::Accepted;
    const char* diagnostic = nullptr;
    explicit operator bool() const { return disposition == BodyDisposition::Accepted; }
};

inline constexpr auto kChangedInputFlag = 65;

namespace implementation {

inline constexpr auto kItemInteraction = 34;
inline constexpr auto kItemStackRequest = 36;
inline constexpr auto kGamePadAndMouse = 5;

inline void Require(bool passed, const char* message) {
    if (!passed) throw BodyCheck{BodyDisposition::InvalidBody, message};
}

inline void RequireRepresentable(bool passed, const char* message) {
    if (!passed) throw BodyCheck{BodyDisposition::CannotRepresent, message};
}

template <typename Read>
[[nodiscard]] BodyCheck CheckBody(Read&& read) {
    try {
        read();
        return {};
    } catch (const BodyCheck& failure) {
        return failure;
    }
}

[[nodiscard]] inline P2225OrdinaryPlayerAuthInputLayout ReadMovementPrefix(
    detail::PlayerAuthInputCursor& cursor, WireModel source) {
    // Until a native preview write is available the model keeps the 2225
    // widths and optional fields, and checks the selected model's input modes.
    const auto layout = detail::readPlayerAuthInputPrefix(cursor);
    Require(layout.has_value(), "invalid shared movement prefix");
    Require(layout->inputMode <= 3 ||
                (source == WireModel::P2259 && layout->inputMode == kGamePadAndMouse),
            "input mode is outside the documented values for the source release");
    return *layout;
}

inline void RequireSharedClientMovement(const P2225OrdinaryPlayerAuthInputLayout& layout) {
    RequireRepresentable(!layout.flags[kChangedInputFlag], "flag 65 changes from InternalUpdate to SwapOffhand");
    RequireRepresentable(layout.inputMode != kGamePadAndMouse, "GamePadAndMouse has no 2225 client input mode");
    RequireRepresentable((layout.playMode <= 2 || layout.playMode == 7) && layout.interactionModel <= 2,
                         "play mode or interaction model is outside the shared client subset");
}

[[nodiscard]] inline P2225OrdinaryPlayerAuthInputLayout ReadOrdinaryMovement(
    std::string_view body, WireModel source) {
    if (body.size() > kPlayerAuthInputFrameBudget)
        throw BodyCheck{BodyDisposition::CapacityExceeded, "PlayerAuthInput body exceeds the replay budget"};
    detail::PlayerAuthInputCursor cursor(body);
    const auto layout = ReadMovementPrefix(cursor, source);
    RequireRepresentable(!layout.flags[kItemInteraction] && !layout.flags[kItemStackRequest],
                         "inventory intent requires a separate replay");

    switch (detail::inspectPlayerMovementInputFields(cursor, layout)) {
    case PlayerMovementInputStatus::Valid:
        return layout;
    case PlayerMovementInputStatus::Unsupported:
        throw BodyCheck{BodyDisposition::CannotRepresent,
                        "inventory payload or block action is outside the ordinary movement subset"};
    case PlayerMovementInputStatus::Malformed:
        throw BodyCheck{BodyDisposition::InvalidBody, "invalid movement optionals, tail or body end"};
    }
    throw std::logic_error("unexpected movement inspection status");
}

} // namespace implementation

[[nodiscard]] inline BodyCheck InspectOrdinaryMovement(
    std::string_view body, WireModel source, P2225OrdinaryPlayerAuthInputLayout& layout) {
    return implementation::CheckBody([&] { layout = implementation::ReadOrdinaryMovement(body, source); });
}

[[nodiscard]] inline BodyCheck ProjectOrdinaryMovement(
    std::string_view body, WireModel source, WireModel target, std::string& output,
    P2225OrdinaryPlayerAuthInputLayout& layout) {
    return implementation::CheckBody([&] {
        const auto read = implementation::ReadOrdinaryMovement(body, source);
        if (source != target) implementation::RequireSharedClientMovement(read);
        output = std::string(body);
        layout = read;
    });
}

} // namespace magicstar::packet_adapters::preview_ingress
