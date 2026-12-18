// Compare both legs against independently encoded Go bodies. The sender's
// position distinguishes each row even when the sound registries coincide.
#include "MagicStar/PacketAdapters/Common/LegacyPlayerNotices.h"
#include "MagicStar/PacketAdapters/P1001/P1001Ingress.h"
#include "MagicStar/PacketAdapters/P1001/P1001ServerNotifications.h"
#include "MagicStar/PacketAdapters/P121/P121Camera.h"
#include "MagicStar/PacketAdapters/P121/P121Gameplay.h"
#include "MagicStar/PacketAdapters/P2168/P2168Ingress.h"
#include "MagicStar/PacketAdapters/P2193/P2193Camera.h"
#include "MagicStar/PacketAdapters/P2193/P2193Ingress.h"
#include "MagicStar/PacketAdapters/P2193/P2193SharedPlay.h"
#include "MagicStar/PacketAdapters/P2193/P2193WorldEgress.h"
#include "MagicStar/PacketAdapters/P2225/P2225Animate.h"
#include "MagicStar/PacketAdapters/P2225/P2225Sound.h"
#include "MagicStar/PacketAdapters/P2259/P2259Routes.h"
#include "MagicStar/PacketAdapters/P924/P924Gameplay.h"
#include "MagicStar/PacketAdapters/P944/P944Gameplay.h"
#include "MagicStar/PacketAdapters/P975/P975Camera.h"
#include "MagicStar/PacketAdapters/P975/P975Gameplay.h"
#include "MagicStar/PacketAdapters/P975/P975PlayerPresentation.h"

#include <array>
#include <fstream>
#include <iostream>
#include <map>
#include <optional>
#include <stdexcept>
#include <vector>

using namespace magicstar::packet_adapters;

namespace {
using BlockSounds = std::array<std::string, 5>;
using ChatMessages = std::array<std::string, 2>;
constexpr std::array noticeIds{64, 64, 64, 64, 139, 139, 139, 152, 152, 152};
constexpr std::array animationIds{28, 29, 36, 37, 38};

struct Events {
    std::array<std::string, 2> disconnects;
    std::string shieldBlock;
    std::vector<std::string> notes;
    std::array<std::array<std::string, 2>, 9> playback;
    std::array<std::string, 9> chestEvents;
    std::array<std::array<std::string, 10>, 2> swings;
    std::string pickup;
    std::array<std::string, 16> absoluteMoves;
    std::array<std::string, noticeIds.size()> playerNotices;
    std::array<std::string, 34> hurt;
    std::array<std::string, animationIds.size()> animations;
    std::array<std::string, 9> effects;
    std::vector<std::string> locks;
    std::array<std::string, 12> text;
    std::map<int, ChatMessages> chat;
    std::map<int, BlockSounds> sounds;
};

std::string readEvent(std::istream& file) {
    const auto length = file.get();
    if (length <= 0) throw std::runtime_error("missing event");
    std::string body(length, '\0');
    if (!file.read(body.data(), length)) throw std::runtime_error("truncated event");
    return body;
}

Events readEvents(int protocol, const std::vector<int>& senders) {
    std::ifstream file(std::to_string(protocol) + ".events", std::ios::binary);
    Events events;
    for (auto& body : events.disconnects) body = readEvent(file);
    events.shieldBlock = readEvent(file);
    events.notes.resize((protocol < 944 ? 22 : 26) * 25);
    for (auto& note : events.notes) note = readEvent(file);
    for (std::size_t i = 0; i < events.playback.size(); ++i) {
        for (auto& sound : events.playback[i]) sound = readEvent(file);
        if (protocol <= 975 || protocol == 2225) events.chestEvents[i] = readEvent(file);
    }
    for (auto& hand : events.swings)
        for (auto& body : hand) body = readEvent(file);
    events.pickup = readEvent(file);
    for (auto& body : events.absoluteMoves) body = readEvent(file);
    for (auto& body : events.animations) body = readEvent(file);
    for (auto& body : events.effects) body = readEvent(file);
    if (protocol <= 975 || protocol == 2225) {
        for (auto& body : events.playerNotices) body = readEvent(file);
        for (auto& body : events.hurt) body = readEvent(file);
        events.locks.resize(2048);
        for (auto& body : events.locks) body = readEvent(file);
    }
    for (auto& body : events.text) body = readEvent(file);
    for (int sender : senders) {
        for (auto& body : events.chat[sender]) body = readEvent(file);
        for (auto& body : events.sounds[sender]) body = readEvent(file);
    }
    if (file.peek() != EOF) throw std::runtime_error("excess events");
    return events;
}

void checkCameraMotion() {
    std::ifstream file("2259.camera", std::ios::binary);
    for (int ease = 0; ease < 32; ++ease) {
        const auto definition = readEvent(file);
        const auto instruction = readEvent(file);
        const auto legacy = readEvent(file);
        std::string output;
        if (!ValidateP2193CameraNotification(338, definition) ||
            InspectP2168CameraSpline(definition) != P2168OptionalBootstrapStatus::kValidated ||
            PrepareP1001Notification(338, definition, output) != P1001NotificationStatus::Preserved ||
            ConvertP2225CameraSplineToP975(definition, output) != CameraPresetsStatus::Converted ||
            output != definition)
            throw std::runtime_error("camera definition with easing " + std::to_string(ease));
        if (!ValidateP2193CameraNotification(300, instruction) ||
            PrepareP1001Notification(300, instruction, output) != P1001NotificationStatus::Preserved ||
            ConvertP2225GameplayToP975(300, instruction, output) != P975GameplayStatus::Converted ||
            output != instruction || !ConvertLegacyCameraInstruction(924, instruction, 0, output) || output != legacy)
            throw std::runtime_error("camera instruction with easing " + std::to_string(ease));
        const int expected = (ease <= 1 || (ease >= 17 && ease <= 22)) ? ease : 0;
        for (const int p : {827, 844, 859, 860, 898}) {
            // This sample starts with five absent operations followed by FOV.
            if (!ConvertLegacyCameraInstruction(p, instruction, 0, output) || output.size() < 16 ||
                output.compare(0, 14, instruction, 0, 14) != 0 || output[14] != expected || output[15] != 0)
                throw std::runtime_error("FOV easing " + std::to_string(ease) + " on " + std::to_string(p));
        }
    }
    if (file.peek() != EOF) throw std::runtime_error("excess camera motion samples");
    std::cout << "32 camera definitions, instructions and 924 projections, 160 legacy FOV checks passed\n";
}

void checkSwings(const std::map<int, Events>& events) {
    const auto& swings = events.at(2225).swings;
    std::size_t deliveries = 0;
    for (const auto& [protocol, expected] : events) {
        for (std::size_t hand = 0; hand < swings.size(); ++hand) {
            for (std::size_t source = 0; source < swings[hand].size(); ++source) {
                const auto& native = swings[hand][source];
                std::string projected;
                if (protocol >= 2225) {
                    projected = native;
                } else if (protocol < 898) {
                    if (!ConvertP2225AnimateToP121(protocol, native, projected))
                        throw std::runtime_error("rejected swing to " + std::to_string(protocol));
                } else if (ProjectP2225LegacyAnimate(native, projected) != AnimateConversionStatus::Converted) {
                    throw std::runtime_error("rejected swing to " + std::to_string(protocol));
                }
                if (projected != expected.swings[hand][source])
                    throw std::runtime_error("swing hand " + std::to_string(hand) + " source " +
                                             std::to_string(source) + " to " + std::to_string(protocol));
                ++deliveries;
            }
        }
    }
    std::cout << deliveries << " swing deliveries across both hands and all sources passed\n";
}

void checkActorUpdates(const std::map<int, Events>& events) {
    const auto& native = events.at(2225);
    for (const auto& [protocol, expected] : events) {
        const auto matches = [&](std::uint32_t id, const std::string& source, const std::string& target) {
            if (protocol <= 975) {
                if (ValidateP975NativeGameplayBody(id, source)) return source == target;
                std::string projected;
                return id == 18 && ConvertP2225GameplayToP975(id, source, projected) == P975GameplayStatus::Converted &&
                       projected == target;
            }
            if (source != target) return false;
            switch (protocol) {
            case 1001: return ClassifyP1001Notification(id) == P1001NotificationRoute::Unrouted;
            case 2168: return IsP2168NativeBootstrapPacket(id);
            case 2193: return DescribeP2193WorldPacket(id).payload == P2193WorldPayload::NativeBody;
            case 2225: return true;
            case 2259: return p2259::SharedServerPacket(id);
            default: return false;
            }
        };
        if (!matches(17, native.pickup, expected.pickup))
            throw std::runtime_error("pickup to " + std::to_string(protocol));
        for (std::size_t flags = 0; flags < native.absoluteMoves.size(); ++flags) {
            if (!matches(18, native.absoluteMoves[flags], expected.absoluteMoves[flags]))
                throw std::runtime_error("absolute move flags " + std::to_string(flags) + " to " + std::to_string(protocol));
        }
    }
    std::cout << events.size() << " pickups and " << events.size() * native.absoluteMoves.size()
              << " absolute movements passed\n";
}

void checkEffects(const std::map<int, Events>& events) {
    const auto& native = events.at(2225);
    std::size_t sent = 0, omitted = 0;
    for (const auto& [protocol, expected] : events) {
        const int lastEffect = protocol < 898 ? 36 : protocol < 2225 ? 37 : 38;
        const auto verify = [&](unsigned id, int effect, const std::string& source, const std::string& target) {
            const bool allowed = effect <= lastEffect;
            std::string output = "unmodified";
            bool accepted = false;
            bool converted = false;
            if (id == 28 && protocol < 898) {
                converted = accepted = ConvertP2225MobEffectToP121(protocol, source, output);
            } else if (protocol <= 975) {
                if (id == 130) converted = accepted = ProjectLegacyPlayerNotice(protocol, id, source, output, 130);
                else accepted = ValidateP975NativeGameplayBody(id, source);
            } else if (protocol == 1001) {
                if (ClassifyP1001Notification(id) != P1001NotificationRoute::Play)
                    throw std::runtime_error("effect bypassed the 1001 play route");
                const auto status = PrepareP1001Notification(id, source, output);
                if (status != P1001NotificationStatus::Omitted && status != P1001NotificationStatus::Preserved)
                    throw std::runtime_error("unexpected effect status for 1001");
                accepted = status == P1001NotificationStatus::Preserved;
            } else if (protocol == 2168) {
                accepted = IsP2168NativeBootstrapPacket(id) && ValidateLegacyEffectNotification(protocol, id, source);
            } else if (protocol == 2193) {
                accepted = P2193SharedPlayNotificationBody(id) == P2193NotificationBody::Validate &&
                           ValidateP2193SharedPlayNotification(id, source);
            } else {
                accepted = protocol == 2225 || (protocol == 2259 && p2259::SharedServerPacket(id));
            }
            if (accepted != allowed || (accepted && (converted ? output : source) != target) ||
                (!converted && output != "unmodified"))
                throw std::runtime_error("effect " + std::to_string(effect) + " in packet " + std::to_string(id) +
                                         " to " + std::to_string(protocol));
            if (accepted) ++sent;
            else ++omitted;
        };
        for (std::size_t i = 0; i < animationIds.size(); ++i)
            verify(130, animationIds[i], native.animations[i], expected.animations[i]);
        for (std::size_t i = 0; i < native.effects.size(); ++i)
            verify(28, 36 + static_cast<int>(i / 3), native.effects[i], expected.effects[i]);
    }
    std::cout << sent << " effects and screen animations passed, " << omitted << " unsupported omitted\n";
}

void checkDisplay(const std::map<int, Events>& events) {
    const auto& native = events.at(2225);
    std::size_t locks = 0, hurt = 0, notices = 0;
    for (const auto& [protocol, expected] : events) {
        if (protocol > 975) continue;
        std::string projected;
        for (std::size_t i = 0; i < noticeIds.size(); ++i) {
            if (!ProjectLegacyPlayerNotice(protocol, noticeIds[i], native.playerNotices[i], projected, 130) ||
                projected != expected.playerNotices[i])
                throw std::runtime_error("player notice " + std::to_string(noticeIds[i]) + " to " + std::to_string(protocol));
            ++notices;
        }
        for (std::size_t cause = 0; cause < native.hurt.size(); ++cause) {
            const auto& source = native.hurt[cause];
            const bool ok = protocol == 975
                ? ProjectActorEvent(source, projected, ActorEventPosition::Optional,
                                    [](auto) { return std::optional<std::int16_t>{}; }, p975_gameplay::actorEvent)
                : ProjectP2225ActorEventToP944(source, projected, nullptr, protocol);
            if (!ok || projected != expected.hurt[cause])
                throw std::runtime_error("Hurt " + std::to_string(cause) + " to " + std::to_string(protocol));
            ++hurt;
        }
        for (std::size_t i = 0; i < native.locks.size(); ++i) {
            const auto& source = native.locks[i];
            const auto ok = protocol < 944
                ? ProjectPositionedInputLocks(protocol, source, {-1.5f, 64, 0.5f}, projected)
                : ProjectLegacyPlayerNotice(protocol, 196, source, projected, 130);
            if (!ok || projected != expected.locks.at(i))
                throw std::runtime_error("input lock " + std::to_string(i) + " to " + std::to_string(protocol));
            ++locks;
        }
    }
    std::cout << notices << " player notices, " << hurt << " Hurt events and "
              << locks << " input lock snapshots passed\n";
}

std::optional<std::string> receiveChat(int protocol, const std::string& body) {
    std::string output;
    if (protocol <= 898) {
        if (ClassifyP121ClientPacket(protocol, 9) == P975ClientRoute::World &&
            ConvertP121TextToP2225(protocol, body, output)) return output;
    } else if (protocol <= 975) {
        if (ClassifyP975ClientPacket(protocol, 9) == P975ClientRoute::World &&
            ValidateP2168PlayerChat(body)) return body;
    } else if (protocol == 1001) {
        if (ClassifyP1001Ingress(9) == P1001IngressRoute::Gameplay &&
            ValidateP1001GameplayRequest(9, '\t' + body, body, 130)) return body;
    } else if (protocol == 2168) {
        const auto request = PrepareP2168IngressPayload('\t' + body, 9, 1, {130}, {});
        if (request.commit == P2168IngressCommit::CurrentPlayer && !request.replacement) return body;
    } else if (protocol == 2193) {
        const auto route = ClassifyP2193IngressRequest(9);
        if (route.gate == P2193IngressGate::SpawnedPlay &&
            ValidateP2193PlayRequest(route.play, 9, body, 130)) return body;
    } else if (protocol == 2225) {
        return body; // Reference encoding only. BDS owns the native client.
    } else if (protocol == 2259) {
        if (p2259::ProjectRequest(9, body, output, 130) == p2259::Ingress::Original) return body;
    }
    return std::nullopt;
}

std::string sendText(int protocol, const std::string& body) {
    std::string output;
    if (protocol <= 898) {
        if (ConvertP2225TextToP121(protocol, body, output)) return output;
    } else if (protocol <= 975) {
        if (ConvertP2225TextToP975(body, output) == P975PresentationStatus::kConverted) return output;
    } else if (protocol == 2193) {
        if (ConvertP2225ChatCommandNotificationToP2193(9, body, output)) return output;
    } else if (protocol == 2259) {
        if (preview_backend::ProjectPacket({PacketDirection::ServerToClient, {2225, 2259}, 9}, body, output))
            return output;
    } else if (protocol == 1001 || protocol == 2225 || (protocol == 2168 && IsP2168NativeBootstrapPacket(9))) {
        return body;
    }
    throw std::runtime_error("rejected text to " + std::to_string(protocol));
}

void checkChat(const std::map<int, Events>& events) {
    const auto& native = events.at(2225);
    for (const auto& [sender, input] : events) {
        for (std::size_t type = 0; type < input.text.size(); ++type) {
            if (sendText(sender, native.text[type]) != input.text[type])
                throw std::runtime_error("text variant " + std::to_string(type) + " to " + std::to_string(sender));
            if (sender != 2225 && receiveChat(sender, input.text[type]).has_value() != (type == 1))
                throw std::runtime_error("text direction " + std::to_string(type) + " from " + std::to_string(sender));
        }
        for (std::size_t i = 0; i < ChatMessages{}.size(); ++i) {
            const auto& chat = input.chat.at(sender)[i];
            const auto canonical = receiveChat(sender, chat);
            if (canonical != native.chat.at(sender)[i] ||
                (sender != 2225 && (receiveChat(sender, chat + '\0') || receiveChat(sender, chat.substr(0, chat.size() - 1)))))
                throw std::runtime_error("chat input " + std::to_string(sender));
            for (const auto& [observer, expected] : events)
                if (sendText(observer, *canonical) != expected.chat.at(sender)[i])
                    throw std::runtime_error("chat " + std::to_string(sender) + " to " + std::to_string(observer));
        }
    }
    std::cout << events.size() * events.size() * ChatMessages{}.size() << " chat deliveries and "
              << events.size() * native.text.size() << " server text variants passed\n";
}

std::string receive(int protocol, unsigned id, const std::string& body) {
    std::string output;
    const auto frame = static_cast<char>(id) + body;
    if (protocol <= 975) {
        const auto route = protocol <= 898 ? ClassifyP121ClientPacket(protocol, id)
                                            : ClassifyP975ClientPacket(protocol, id);
        if (id == 5) {
            if (route == P975ClientRoute::Bootstrap && ConvertLegacyDisconnectToP2225(protocol, body, output))
                return output;
        } else if (route == P975ClientRoute::World) {
            const auto status = protocol == 975 ? ConvertP975LevelSoundEventFrameToP2225(frame, output)
                                                 : ConvertLegacyLevelSoundToP2225(protocol, frame, output);
            if (status == SoundConversionStatus::Converted && output.starts_with(char(123)))
                return output.substr(1);
        }
    } else if (protocol == 1001) {
        if (id == 5 ? ValidateP1001BootstrapRequest(id, frame, body)
                    : ValidateP1001GameplayRequest(id, frame, body, 130)) return body;
    } else if (protocol == 2168) {
        if (id == 5 ? ValidateP2168PlayerServiceRequest(id, body)
                    : ValidateP2168PlayerRequest(id, body, 130)) return body;
    } else if (protocol == 2193) {
        if (id == 5 ? ValidateP2193Disconnect(body) : ValidateP2193SharedPlayRequest(id, body)) return body;
    } else if (protocol == 2225) {
        return body;
    } else if (protocol == 2259) {
        if (p2259::ProjectRequest(id, body, output, 130) == p2259::Ingress::Projected) return output;
    }
    throw std::runtime_error("rejected request " + std::to_string(id) + " from " + std::to_string(protocol));
}

std::string sendSound(int protocol, const std::string& body) {
    std::string output;
    if (protocol <= 944) {
        if (ProjectP2225LevelSoundToP944(body, output, protocol)) return output;
    } else if (protocol == 975) {
        if (ConvertP2225LevelSoundEventToP975(body, output) == SoundConversionStatus::Converted) return output;
    } else if (protocol == 1001) {
        const auto status = PrepareP1001Notification(123, body, output);
        if (status == P1001NotificationStatus::Preserved) return body;
        if (status == P1001NotificationStatus::Converted) return output;
    } else if (protocol == 2168) {
        if (PrepareP2168SoundEgress(123, body, output) == P2168SoundEgressStatus::Converted) return output;
    } else if (protocol == 2193) {
        output = body;
        if (PrepareP2193LevelSoundNotification(output)) return output;
    } else if (protocol == 2225) {
        return body;
    } else if (protocol == 2259) {
        if (p2259::ProjectBlockItems(123, body, output)) return output;
    }
    throw std::runtime_error("rejected sound to " + std::to_string(protocol));
}

std::string sendPlayback(int protocol, const std::string& body) {
    std::string output;
    if (protocol < 944) {
        if (ConvertP2225PositionPacketToP924(86, body, output)) return output;
    } else if (protocol == 944) {
        if (ProjectP2225PlaySoundToP944(body, output)) return output;
    } else if (protocol == 975) {
        if (ConvertP2225PlaySoundToP975(body, output) == SoundConversionStatus::Converted) return output;
    } else if (protocol == 1001) {
        if (convertP2225PlaySoundToP1001(body, output) == SoundConversionStatus::Converted) return output;
    } else if (protocol == 2168) {
        if (PrepareP2168SoundEgress(86, body, output) == P2168SoundEgressStatus::Converted) return output;
    } else if (protocol == 2193) {
        if (auto packet = PrepareP2193SoundPacket(86, body)) return packet->body;
    } else if (protocol == 2225) {
        return body;
    } else if (protocol == 2259) {
        if (preview_backend::ProjectPacket({PacketDirection::ServerToClient, {2225, 2259}, 86}, body, output))
            return output;
    }
    throw std::runtime_error("rejected PlaySound to " + std::to_string(protocol));
}

void checkServerSounds(const std::map<int, Events>& events) {
    const auto& native = events.at(2225);
    std::size_t delivered = 0, omitted = 0, playback = 0, chests = 0;
    for (const auto& [protocol, expected] : events) {
        std::size_t next = 0;
        for (std::size_t i = 0; i < native.notes.size(); ++i) {
            const auto& note = native.notes[i];
            const auto instrument = i / 25;
            if (protocol < 944 && instrument >= 16 && instrument <= 19) {
                std::string out = "unchanged";
                if (ProjectP2225LevelSoundToP944(note, out, protocol) || out != "unchanged")
                    throw std::runtime_error("unavailable trumpet emitted to " + std::to_string(protocol));
                ++omitted;
                continue;
            }
            if (sendSound(protocol, note) != expected.notes.at(next++))
                throw std::runtime_error("wrong instrument or pitch at note " + std::to_string(i) +
                                         " for " + std::to_string(protocol));
            ++delivered;
        }
        if (next != expected.notes.size()) throw std::runtime_error("unmatched instrument table");
        for (std::size_t i = 0; i < native.playback.size(); ++i) {
            for (std::size_t j = 0; j < native.playback[i].size(); ++j) {
                if (sendPlayback(protocol, native.playback[i][j]) != expected.playback[i][j])
                    throw std::runtime_error("wrong position or playback controls for " + std::to_string(protocol));
                ++playback;
            }
            if (protocol > 975) continue;
            std::string out;
            const auto& chest = native.chestEvents[i];
            const bool ok = protocol < 944 ? ConvertP2225PositionPacketToP924(26, chest, out)
                : ConvertP2225BlockEventToP975(chest, out) == P975LevelEventStatus::Converted;
            if (!ok || out != expected.chestEvents[i])
                throw std::runtime_error("wrong chest opener position for " + std::to_string(protocol));
            ++chests;
        }
    }
    std::cout << delivered << " notes, " << omitted << " omitted trumpets, " << playback
              << " positioned sounds and " << chests << " chest events passed\n";
}
} // namespace

int main(int argc, char** argv) try {
    std::vector<int> protocols;
    for (int i = 1; i < argc; ++i) protocols.push_back(std::stoi(argv[i]));
    std::map<int, Events> events;
    for (int p : protocols) events.emplace(p, readEvents(p, protocols));
    if (events.size() != 24 || protocols.size() != 24) throw std::runtime_error("incomplete protocol set");
    checkSwings(events);
    checkActorUpdates(events);
    checkEffects(events);
    checkServerSounds(events);
    checkDisplay(events);
    checkChat(events);
    checkCameraMotion();
    const auto& native = events.at(2225);
    // A shield block is a server combat outcome. Do not use an inbound
    // advisory sound as proof that a player successfully blocked an attack.
    for (const auto& [observer, expected] : events)
        if (sendSound(observer, native.shieldBlock) != expected.shieldBlock)
            throw std::runtime_error("shield block sound to " + std::to_string(observer));
    if (ValidateP2193SharedPlayRequest(123, events.at(2193).shieldBlock))
        throw std::runtime_error("2193 admitted a server-only shield sound");
    for (const auto& [sender, input] : events) {
        for (std::size_t i = 0; i < input.disconnects.size(); ++i)
            if (receive(sender, 5, input.disconnects[i]) != native.disconnects[i])
                throw std::runtime_error("disconnect mismatch from " + std::to_string(sender));
        const auto& sounds = input.sounds.at(sender);
        for (std::size_t i = 0; i < sounds.size(); ++i) {
            const auto canonical = receive(sender, 123, sounds[i]);
            const auto sample = std::to_string(sender) + "/" + std::to_string(i);
            if (canonical != native.sounds.at(sender)[i]) throw std::runtime_error("sound input " + sample);
            for (const auto& [observer, expected] : events)
                if (sendSound(observer, canonical) != expected.sounds.at(sender)[i])
                    throw std::runtime_error("sound " + sample + " to " + std::to_string(observer));
        }
    }
    const auto pairs = events.size() * events.size();
    std::cout << events.size() * native.disconnects.size() << " disconnects and " << pairs
              << " ordered sound pairs (" << pairs * BlockSounds{}.size() << " updates), "
              << events.size() << " shield sound deliveries passed\n";
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
