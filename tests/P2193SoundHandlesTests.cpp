#include "MagicStar/PacketAdapters/p2193_sound.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace magicstar::tests {
namespace {

using namespace std::string_literals;
using namespace std::string_view_literals;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

} // namespace

void runP2193SoundHandlesTests() {
    using namespace packet_adapters;
    using Status = SoundConversionStatus;

    constexpr auto handle_bytes = "\x11\x32\x54\x76\x98\xba\xdc\xfe"sv;
    constexpr std::uint64_t handle_id = 0xfedcba9876543211ULL;
    constexpr auto play_prefix = "\x09" "note.harp\x22\x82\x01\x2d\0\0\x20\x3f\0\0\xb0\x3f"sv;
    auto create = std::string(play_prefix);
    create.append("\x04\x01\x01"sv); // Two loops, bypass range check and present handle.
    create.append(handle_bytes);
    create.append("\x01\0\0\x20\x40"sv); // Present playback position 2.5.

    std::optional<std::uint64_t> play_handle;
    require(InspectP2193PlaySound(create, play_handle) == Status::Converted && play_handle == handle_id,
            "playback retains the handle across optional fields");
    for (std::size_t size = 0; size < create.size(); ++size) {
        require(InspectP2193PlaySound(std::string_view(create).substr(0, size), play_handle) == Status::Malformed
                    && play_handle == handle_id,
                "truncated playback must not publish a handle");
    }
    require(InspectP2193PlaySound(create + '\0', play_handle) == Status::Malformed,
            "playback body must be consumed in full");

    const auto unbound = std::string(play_prefix) + "\0\0\0\0"s;
    require(InspectP2193PlaySound(unbound, play_handle) == Status::Converted && !play_handle,
            "absent playback handle remains distinct from handle zero");
    require(ValidateP2193SoundNotification(86, unbound), "shared notification still admits unbound playback");
    require(!ValidateP2193SoundNotification(86, create), "shared notification cannot bypass handle routing");
    auto zero_handle_create = create;
    zero_handle_create.replace(play_prefix.size() + 3, handle_bytes.size(), handle_bytes.size(), '\0');
    require(InspectP2193PlaySound(zero_handle_create, play_handle) == Status::Converted && play_handle == 0,
            "zero can be a present handle");

    const auto record = "\x22\x82\x01\x2d"s.append(handle_bytes);
    std::uint64_t record_handle = 0;
    require(InspectP2193RecordStarted(record, record_handle) == Status::Converted && record_handle == handle_id,
            "record coordinates and handle consume the entire body");
    for (std::size_t size = 0; size < record.size(); ++size) {
        require(InspectP2193RecordStarted(std::string_view(record).substr(0, size), record_handle)
                    == Status::Malformed && record_handle == handle_id,
                "truncated record must not publish a handle");
    }
    require(InspectP2193RecordStarted(record + '\0', record_handle) == Status::Malformed,
            "record body must be consumed in full");
    require(InspectP2193RecordStarted("\x80\0\0\0"s.append(handle_bytes), record_handle) == Status::Malformed,
            "record coordinates must use canonical varints");

    // Native 2225 tag and event byte precede each typed payload. Native 2168
    // goldens supply the same union arm in all seven slots.
    constexpr std::array<std::string_view, 7> source_events{
        "\0\0"sv,
        "\1\1\0\0\x20\x3f"sv,
        "\2\2\0\0\xb0\x3f"sv,
        "\3\3\0\0\x20\x40\0\0\xc0\x3e"sv,
        "\4\4\0\0\x70\x40"sv,
        "\5\5"sv,
        "\6\6"sv,
    };
    constexpr std::array<std::string_view, 7> target_arms{
        "\0"sv,
        "\1\0\0\x20\x3f"sv,
        "\2\0\0\xb0\x3f"sv,
        "\3\0\0\x20\x40\0\0\xc0\x3e"sv,
        "\4\0\0\x70\x40"sv,
        "\5"sv,
        "\6"sv,
    };
    for (std::uint32_t event = 0; event < source_events.size(); ++event) {
        const auto source = std::string(handle_bytes).append(source_events[event]);
        std::string expected(handle_bytes);
        for (unsigned slot = 0; slot < 7; ++slot) expected.append(target_arms[event]);
        std::string output;
        P2193SoundUpdate update{};
        require(ConvertP2225SoundUpdateToP2193(source, output, update) == Status::Converted
                    && output == expected && update.handle == record_handle && update.type == event
                    && update.stopsPlayback() == (event == 0),
                "each typed event projects into all seven 2193 slots for the same handle");
        for (std::size_t size = 0; size < source.size(); ++size) {
            require(ConvertP2225SoundUpdateToP2193(std::string_view(source).substr(0, size), output, update)
                        == Status::Malformed && output == expected && update.handle == handle_id && update.type == event,
                    "truncated update must not publish partial results");
        }
        require(ConvertP2225SoundUpdateToP2193(source + '\0', output, update) == Status::Malformed
                    && output == expected,
                "update body must be consumed in full");
    }

    std::string output = "sentinel";
    P2193SoundUpdate update{handle_id, 6};
    require(ConvertP2225SoundUpdateToP2193(std::string(handle_bytes) + "\0\1"s, output, update)
                == Status::Unsupported && output == "sentinel" && update.type == 6,
            "the two 2225 discriminators must agree");
    require(ConvertP2225SoundUpdateToP2193(std::string(handle_bytes) + "\7\7"s, output, update)
                == Status::Unsupported,
            "unknown source event cannot be projected");
    require(ConvertP2225SoundUpdateToP2193(std::string(handle_bytes) + "\1\1\0\0\x80\x7f"s, output, update)
                == Status::Malformed,
            "nonfinite source volume must be rejected");

    const std::string oversize(kP2225SoundBodyBudget + 1, '\0');
    require(InspectP2193PlaySound(oversize, play_handle) == Status::TooLarge
                && InspectP2193RecordStarted(oversize, record_handle) == Status::TooLarge
                && ConvertP2225SoundUpdateToP2193(oversize, output, update) == Status::TooLarge,
            "sound lifecycle readers share the existing body budget");
}

} // namespace magicstar::tests
