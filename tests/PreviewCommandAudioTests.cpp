#include "MagicStar/PacketAdapters/Preview/PreviewCommandEditors.h"
#include "MagicStar/PacketAdapters/Preview/PreviewTransferAudio.h"

#include <stdexcept>
#include <string>

namespace magicstar::tests {
namespace {

using namespace packet_adapters;
using namespace packet_adapters::preview_wire;
using namespace std::string_literals;
namespace commands = packet_adapters::preview_command;
namespace audio = packet_adapters::preview_audio;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void checkCommandRequestAndEditor() {
    const auto requestFields = "\1x\6player"s + std::string(26, '\0');
    const auto request = requestFields + "\7initial";
    auto output = request;
    commands::VersionPolicy policy;
    require(commands::ProjectRequest(output, output, policy) && output == request &&
                policy == commands::VersionPolicy::ExplicitCommon,
            "project a shared explicit command version even when the output owns the input");
    const auto latest = requestFields + "\6latest";
    require(commands::InspectRequest(latest, policy) && policy == commands::VersionPolicy::ReceiverSelected &&
                commands::ProjectRequest(latest, output, policy).disposition == BodyDisposition::CannotRepresent &&
                output == request,
            "leave command version latest to the receiver");

    constexpr auto editor = commands::EditorPacket::CommandBlockUpdate;
    const auto common = "\0\x2a"s + std::string(10, '\0');
    require(commands::ProjectRequest(requestFields + '\0', output, policy).disposition ==
                BodyDisposition::InvalidBody && policy == commands::VersionPolicy::ReceiverSelected,
            "an empty command version does not change the prior selection");
    commands::EditorLayout layout;
    require(commands::ProjectEditor(common, editor, WireModel::P2225, WireModel::P2259, output, layout) &&
                output == common + '\0' && layout.shared_size == common.size() && !layout.preview_flag,
            "append the disabled preview flag without changing editor fields");
    const auto disabled = output;
    const auto enabled = common + '\1';
    require(commands::InspectEditor(enabled, editor, WireModel::P2259, layout) && layout.preview_flag &&
                commands::ProjectEditor(enabled, editor, WireModel::P2259, WireModel::P2225, output, layout)
                    .disposition == BodyDisposition::CannotRepresent &&
                commands::ProjectEditor(enabled + '\0', editor, WireModel::P2259, WireModel::P2225, output, layout)
                    .disposition == BodyDisposition::InvalidBody &&
                output == disabled && layout.preview_flag,
            "separate a present editor setting from a malformed tail and retain output on failure");

    constexpr auto commandSize = commands::kRequestBodyBudget - 14;
    auto exact = "\0\x2a"s;
    wire::appendVarUInt32(exact, static_cast<std::uint32_t>(commandSize));
    exact.append(commandSize, 'x');
    exact.append(9, '\0');
    require(exact.size() == commands::kRequestBodyBudget &&
                commands::ProjectEditor(exact, editor, WireModel::P2225, WireModel::P2259, output, layout)
                    .disposition == BodyDisposition::CapacityExceeded &&
                output == disabled && layout.preview_flag,
            "count the new flag against the target editor body budget");
}

void checkCommandOutput() {
    const auto prefix = "\6player"s + std::string(25, '\0') + "\7dataset"s + std::string(4, '\0') + '\2';
    const auto first = "\1a\0\1\2hi"s;
    const auto second = "\1b\1\0"s;
    const auto dataset = "\1\2{}"s;
    const auto common = prefix + first + second + dataset;
    auto output = common;
    commands::OutputLayout layout;
    require(commands::ProjectOutput(output, WireModel::P2225, WireModel::P2259, output, layout) &&
                output == prefix + first + '\0' + second + '\0' + dataset &&
                layout.message_count == 2 && layout.raw_message_count == 0,
            "add message markers before the next message and preserve dataset bytes");
    require(commands::ProjectOutput(output, WireModel::P2259, WireModel::P2225, output, layout) &&
                output == common,
            "round-trip command output in the same storage");

    const auto raw = prefix + first + "\1\3raw"s + second + '\0' + dataset;
    require(commands::InspectOutput(raw, WireModel::P2259, layout) && layout.raw_message_count == 1 &&
                commands::ProjectOutput(raw, WireModel::P2259, WireModel::P2225, output, layout)
                    .disposition == BodyDisposition::CannotRepresent &&
                commands::ProjectOutput(raw.substr(0, raw.size() - 1), WireModel::P2259, WireModel::P2225,
                                        output, layout).disposition == BodyDisposition::InvalidBody &&
                output == common && layout.message_count == 2 && layout.raw_message_count == 1,
            "inspect raw text but validate the entire dataset before refusing projection");
}

void checkTransferAndAudio() {
    const auto transfer = "\3srv\xbc\x4a\1\0"s;
    auto output = transfer;
    audio::TransferLayout transferLayout;
    constexpr auto base = audio::TransferFormat::Gathering;
    constexpr auto withUi = audio::TransferFormat::GatheringWithOptionalUi;
    require(audio::ProjectTransfer(output, base, withUi, output, transferLayout) &&
                output == transfer + '\0' && !transferLayout.gathering_present && !transferLayout.ui_present,
            "preserve transfer framing and append one absent UI marker");
    const auto transferWithUi = transfer + '\1' + std::string(10, '\0');
    require(audio::InspectTransfer(transferWithUi, withUi, transferLayout) &&
                transferLayout.ui_present &&
                audio::ProjectTransfer(transferWithUi, withUi, base, output, transferLayout)
                    .disposition == BodyDisposition::CannotRepresent &&
                output == transfer + '\0' && transferLayout.ui_present,
            "inspect a complete transfer UI without projecting its behavior");

    const auto sound = "\1s"s + std::string(15, '\0');
    const auto attached = sound + "\0\1\0"s;
    audio::SoundLayout soundLayout;
    constexpr auto withSoundOptions = audio::SoundFormat::WithDelayAndAttachment;
    require(audio::InspectSound(attached, withSoundOptions, soundLayout) &&
                soundLayout.shared_size == sound.size() && !soundLayout.delay_present && soundLayout.attached_actor == 0 &&
                audio::ProjectSound(attached, withSoundOptions, audio::SoundFormat::Base, output, soundLayout)
                    .disposition == BodyDisposition::CannotRepresent &&
                output == transfer + '\0' && soundLayout.attached_actor == 0,
            "distinguish a present zero actor value from absence");

    const auto envelope = "\3a\0b\2c\0\5music"s;
    const auto audioBody = envelope + sound;
    output = audioBody;
    audio::SignedAudioLayout audioLayout;
    require(audio::ProjectSignedAudio(output, WireModel::P2225, WireModel::P2259, output, audioLayout) &&
                output == audioBody + "\0\0"s && audioLayout.playback == audio::PlaybackType::Music &&
                audioLayout.metadata_bytes == 3 && audioLayout.content_bytes == 2,
            "preserve signed data and nested sound fields through an aliased projection");
    const auto preview = output;
    const auto concurrent = "\3a\0b\2c\0\17concurrentmusic"s + sound + "\0\0"s;
    require(audio::InspectSignedAudio(concurrent, WireModel::P2259, audioLayout) &&
                audioLayout.playback == audio::PlaybackType::ConcurrentMusic &&
                audio::ProjectSignedAudio(concurrent, WireModel::P2259, WireModel::P2225, output, audioLayout)
                    .disposition == BodyDisposition::CannotRepresent &&
                audio::ProjectSignedAudio(concurrent.substr(0, concurrent.size() - 1),
                                          WireModel::P2259, WireModel::P2225, output, audioLayout)
                    .disposition == BodyDisposition::InvalidBody &&
                output == preview && audioLayout.playback == audio::PlaybackType::ConcurrentMusic,
            "validate the nested sound before ruling out preview playback");
}

} // namespace

void runPreviewCommandAudioTests() {
    checkCommandRequestAndEditor();
    checkCommandOutput();
    checkTransferAndAudio();
}

} // namespace magicstar::tests
