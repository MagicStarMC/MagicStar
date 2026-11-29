#include "ReplayPlayerIngress.h"

#include "MagicStar/PacketAdapters/Preview/PreviewTransferAudio.h"

#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

using namespace magicstar::packet_adapters;
using namespace magicstar::replay;
namespace audio = magicstar::packet_adapters::preview_audio;

void WriteSoundLayout(const audio::SoundLayout& layout, std::ostream& fields) {
    fields << ",\"delay_present\":" << std::boolalpha << layout.delay_present;
    fields << ",\"attached_actor_runtime_id\":";
    if (layout.attached_actor) fields << *layout.attached_actor;
    else fields << "null";
}

} // namespace

int main(int argc, char** argv) try {
    if (argc != 4) {
        std::cerr << "Usage: replay_transfer_audio "
                     "inspect-2225|inspect-preview|project-to-preview|project-to-2225 85|86|359 BODY.bin\n";
        return 2;
    }
    const auto operation = ReadOperation(argv[1]);
    const auto source = ToWireModel(operation.source);
    const std::string_view packet(argv[2]);
    const auto budget = packet == "86" ? kP2225SoundBodyBudget : audio::kTransferAndAudioBodyBudget;
    const auto body = ReadBody(argv[3], budget, "transfer or audio");
    std::ostringstream fields;
    std::string projected;
    if (packet == "85") {
        audio::TransferLayout layout;
        const auto sourceFormat = audio::TransferFormatFor(static_cast<ProtocolId>(source)).value();
        const auto check = operation.target
            ? audio::ProjectTransfer(body, sourceFormat,
                  audio::TransferFormatFor(static_cast<ProtocolId>(ToWireModel(*operation.target))).value(),
                  projected, layout)
            : audio::InspectTransfer(body, sourceFormat, layout);
        if (!check) throw std::runtime_error(check.diagnostic);
        fields << ",\"gathering_present\":" << std::boolalpha << layout.gathering_present
               << ",\"transfer_ui_present\":" << layout.ui_present;
    } else if (packet == "86") {
        audio::SoundLayout layout;
        const auto sourceFormat = audio::SoundFormatFor(static_cast<ProtocolId>(source)).value();
        const auto check = operation.target
            ? audio::ProjectSound(body, sourceFormat,
                  audio::SoundFormatFor(static_cast<ProtocolId>(ToWireModel(*operation.target))).value(),
                  projected, layout)
            : audio::InspectSound(body, sourceFormat, layout);
        if (!check) throw std::runtime_error(check.diagnostic);
        WriteSoundLayout(layout, fields);
    } else if (packet == "359") {
        audio::SignedAudioLayout layout;
        const auto check = operation.target
            ? audio::ProjectSignedAudio(body, source, ToWireModel(*operation.target), projected, layout)
            : audio::InspectSignedAudio(body, source, layout);
        if (!check) throw std::runtime_error(check.diagnostic);
        const auto* playback = layout.playback == audio::PlaybackType::Music ? "music" :
                               layout.playback == audio::PlaybackType::Sound ? "sound" : "concurrentmusic";
        fields << ",\"playback_type\":\"" << playback << "\""
               << ",\"signed_metadata_bytes\":" << layout.metadata_bytes
               << ",\"signed_content_bytes\":" << layout.content_bytes;
        WriteSoundLayout(layout.sound, fields);
    } else {
        throw std::runtime_error("expected packet ID 85, 86 or 359");
    }
    std::cout << "{\"packet_id\":" << packet << ",\"wire_model\":\"" << ModelName(operation.source)
              << '"' << fields.str();
    if (operation.target)
        std::cout << ",\"target_wire_model\":\"" << ModelName(*operation.target)
                  << "\",\"projected_body_hex\":\"" << Hex(projected) << '"';
    std::cout << "}\n";
} catch (const std::exception& error) {
    std::cerr << "Transfer audio replay failed: " << error.what() << '\n';
    return 1;
}
