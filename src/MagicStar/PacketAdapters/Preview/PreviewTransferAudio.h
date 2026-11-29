#pragma once

#include "MagicStar/PacketAdapters/Common/AdapterContract.h"
#include "MagicStar/PacketAdapters/Preview/PreviewWireModel.h"
#include "MagicStar/PacketAdapters/P2225/P2225SoundReader.h"
#include "MagicStar/PacketAdapters/P2225/P2225TransferReader.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace magicstar::packet_adapters::preview_audio {

using preview_wire::BodyCheck;
using preview_wire::BodyDisposition;
using preview_wire::WireModel;

inline constexpr std::size_t kTransferAndAudioBodyBudget = 1024 * 1024;

enum class PlaybackType { Music, Sound, ConcurrentMusic };

enum class TransferFormat { Gathering, GatheringWithOptionalUi };

[[nodiscard]] constexpr std::optional<TransferFormat> TransferFormatFor(ProtocolId protocol) noexcept {
    switch (protocol) {
    case 2168:
    case 2225: return TransferFormat::Gathering;
    case 2259: return TransferFormat::GatheringWithOptionalUi;
    default: return std::nullopt;
    }
}

enum class SoundFormat { Base, WithDelayAndAttachment };

[[nodiscard]] constexpr std::optional<SoundFormat> SoundFormatFor(ProtocolId protocol) noexcept {
    switch (protocol) {
    case 2193:
    case 2225: return SoundFormat::Base;
    case 2259: return SoundFormat::WithDelayAndAttachment;
    default: return std::nullopt;
    }
}

struct TransferLayout {
    std::size_t shared_size = 0;
    bool gathering_present = false;
    bool ui_present = false;
};

struct SoundLayout {
    std::size_t shared_size = 0;
    bool delay_present = false;
    std::optional<std::uint64_t> attached_actor;
};

struct SignedAudioLayout {
    PlaybackType playback = PlaybackType::Music;
    std::size_t metadata_bytes = 0;
    std::size_t content_bytes = 0;
    SoundLayout sound;
};

namespace implementation {

inline constexpr BodyCheck kInputLimit{
    BodyDisposition::CapacityExceeded, "transfer or audio body exceeds the replay budget"};

struct SignedAudioPrefix {
    PlaybackType playback;
    std::size_t metadata_bytes;
    std::size_t content_bytes;
    std::size_t encoded_size;
};

[[nodiscard]] inline BodyCheck ReadSignedAudioPrefix(
    std::string_view body, WireModel source, SignedAudioPrefix& prefix) {
    if (body.size() > kTransferAndAudioBodyBudget) return kInputLimit;
    detail::P2225InventoryCursor cursor(body);
    const auto metadata = cursor.slice();
    const auto content = cursor.slice();
    const auto playback = cursor.slice();
    constexpr std::size_t kSignedFieldBudget = 32768;
    if (!cursor.valid() || metadata.size() > kSignedFieldBudget || content.size() > kSignedFieldBudget)
        return {BodyDisposition::InvalidBody, "invalid signed audio framing"};

    PlaybackType type;
    if (playback == "music") type = PlaybackType::Music;
    else if (playback == "sound") type = PlaybackType::Sound;
    else if (source == WireModel::P2259 && playback == "concurrentmusic") type = PlaybackType::ConcurrentMusic;
    else return {BodyDisposition::InvalidBody, "unrecognized audio playback type"};
    prefix = {type, metadata.size(), content.size(), cursor.offset()};
    return {};
}

} // namespace implementation

[[nodiscard]] inline BodyCheck InspectSound(std::string_view body, SoundFormat source, SoundLayout& layout) {
    SoundLayout parsed;
    BodyCheck tailCheck;
    detail::P2225PlaySoundView view;
    const auto status = detail::ReadPlaySoundWithTail(body, view, [&](detail::P2225InventoryCursor& cursor) {
        parsed.shared_size = cursor.offset();
        if (source != SoundFormat::WithDelayAndAttachment) return;

        // The current body model uses the pinned 2225 optional-field encoding.
        parsed.delay_present = cursor.boolean();
        if (parsed.delay_present && !detail::readFiniteSoundFloat(cursor)) {
            tailCheck = {BodyDisposition::InvalidBody, "invalid sound start delay"};
            return;
        }
        if (cursor.boolean()) {
            std::size_t width = 0;
            parsed.attached_actor = wire::readVarUInt<std::uint64_t>(body.substr(cursor.offset()), width);
            if (!parsed.attached_actor) {
                tailCheck = {BodyDisposition::InvalidBody, "invalid attached actor runtime ID"};
                return;
            }
            cursor.take(width);
        }
    });
    if (!tailCheck) return tailCheck;
    if (status != SoundConversionStatus::Converted)
        return {status == SoundConversionStatus::TooLarge ? BodyDisposition::CapacityExceeded :
                    BodyDisposition::InvalidBody, "invalid PlaySound body or tail"};
    layout = parsed;
    return {};
}

[[nodiscard]] inline BodyCheck InspectTransfer(
    std::string_view body, TransferFormat source, TransferLayout& layout) {
    if (body.size() > kTransferAndAudioBodyBudget) return implementation::kInputLimit;
    detail::P2225InventoryCursor cursor(body);
    const auto gathering = detail::ReadP2225TransferFields(cursor);
    if (!gathering) return {BodyDisposition::InvalidBody, "invalid transfer fields"};

    const auto sharedSize = cursor.offset();
    const bool ui = source == TransferFormat::GatheringWithOptionalUi && cursor.boolean();
    if (ui) {
        cursor.slice();
        cursor.slice();
        cursor.boolean();
        cursor.boolean();
        cursor.slice();
        cursor.boolean();
        if (!detail::readFiniteSoundFloat(cursor)) return {BodyDisposition::InvalidBody, "invalid transfer UI delay"};
    }
    if (!cursor.finished()) return {BodyDisposition::InvalidBody, "invalid transfer tail or body end"};
    layout = {sharedSize, *gathering, ui};
    return {};
}

[[nodiscard]] inline BodyCheck ProjectTransfer(
    std::string_view body, TransferFormat source, TransferFormat target, std::string& output, TransferLayout& layout) {
    TransferLayout parsed;
    const auto check = InspectTransfer(body, source, parsed);
    if (!check) return check;
    if (parsed.ui_present)
        return {BodyDisposition::CannotRepresent, "transfer UI requires verified native behavior"};
    const auto markerSize = target == TransferFormat::GatheringWithOptionalUi ? 1U : 0U;
    if (parsed.shared_size + markerSize > kTransferAndAudioBodyBudget)
        return {BodyDisposition::CapacityExceeded, "projected transfer or audio body exceeds the replay budget"};

    std::string projected(body.substr(0, parsed.shared_size));
    projected.append(markerSize, '\0');
    output = std::move(projected);
    layout = parsed;
    return {};
}

[[nodiscard]] inline BodyCheck ProjectSound(
    std::string_view body, SoundFormat source, SoundFormat target, std::string& output, SoundLayout& layout) {
    SoundLayout parsed;
    const auto check = InspectSound(body, source, parsed);
    if (!check) return check;
    if (parsed.delay_present || parsed.attached_actor)
        return {BodyDisposition::CannotRepresent, "delay or attachment requires verified native playback"};
    const auto markerSize = target == SoundFormat::WithDelayAndAttachment ? 2U : 0U;
    if (parsed.shared_size + markerSize > kP2225SoundBodyBudget)
        return {BodyDisposition::CapacityExceeded, "projected PlaySound exceeds the replay budget"};

    std::string projected(body.substr(0, parsed.shared_size));
    projected.append(markerSize, '\0');
    output = std::move(projected);
    layout = parsed;
    return {};
}

[[nodiscard]] inline BodyCheck InspectSignedAudio(
    std::string_view body, WireModel source, SignedAudioLayout& layout) {
    implementation::SignedAudioPrefix prefix{};
    const auto check = implementation::ReadSignedAudioPrefix(body, source, prefix);
    if (!check) return check;
    SoundLayout sound;
    const auto sourceFormat = SoundFormatFor(static_cast<ProtocolId>(source)).value();
    const auto nested = InspectSound(body.substr(prefix.encoded_size), sourceFormat, sound);
    if (!nested) return nested;
    layout = {prefix.playback, prefix.metadata_bytes, prefix.content_bytes, sound};
    return {};
}

[[nodiscard]] inline BodyCheck ProjectSignedAudio(
    std::string_view body, WireModel source, WireModel target, std::string& output, SignedAudioLayout& layout) {
    implementation::SignedAudioPrefix prefix{};
    const auto check = implementation::ReadSignedAudioPrefix(body, source, prefix);
    if (!check) return check;
    SoundLayout sound;
    std::string projectedSound;
    const auto sourceFormat = SoundFormatFor(static_cast<ProtocolId>(source)).value();
    const auto targetFormat = SoundFormatFor(static_cast<ProtocolId>(target)).value();
    const auto nested = ProjectSound(body.substr(prefix.encoded_size), sourceFormat, targetFormat, projectedSound, sound);
    if (!nested) return nested;
    if (prefix.playback == PlaybackType::ConcurrentMusic)
        return {BodyDisposition::CannotRepresent, "concurrent music requires verified native playback"};

    // The signature and content retain their exact framing before the sound body.
    std::string projected(body.substr(0, prefix.encoded_size));
    projected.append(projectedSound);
    output = std::move(projected);
    layout = {prefix.playback, prefix.metadata_bytes, prefix.content_bytes, sound};
    return {};
}

} // namespace magicstar::packet_adapters::preview_audio
