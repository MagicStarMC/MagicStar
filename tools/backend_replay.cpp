// Offline projection of sanitized, locally captured vanilla packet bodies.
// The transport and the authentication exchange are deliberately not replayed.
#include "MagicStar/Translation/Session.h"
#include "MagicStar/Registries/Items120.h"
#include "MagicStar/Native/VanillaDefinitions.h"
#include "MagicStar/Runtime/P120Protocol.h"

#include <array>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <stdexcept>

namespace {
namespace fs = std::filesystem;
using namespace magicstar::translation;
using magicstar::native::Sha256Lowercase;

std::string load(const fs::path& path) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    if (!input || input.tellg() < 0 || input.tellg() > 8 * 1024 * 1024)
        throw std::runtime_error("missing or oversized sample " + path.string());
    std::string bytes(static_cast<std::size_t>(input.tellg()), 0);
    input.seekg(0);
    if (!input.read(bytes.data(), static_cast<std::streamsize>(bytes.size())))
        throw std::runtime_error("incomplete sample " + path.string());
    return bytes;
}

std::string name(unsigned id, unsigned index = 1) {
    return std::to_string(1000 + id).substr(1) + "-" + std::to_string(100 + index).substr(1) + ".bin";
}

std::string syntheticLogin(int protocol) {
    std::string login("\x01\0\0", 3);
    login.push_back(static_cast<char>(protocol >> 8));
    login.push_back(static_cast<char>(protocol));
    login.append("\x0a\x01\0\0\0x\x01\0\0\0y", 11);
    return login;
}

constexpr const char* describe(Action action) {
    switch (action) {
    case Action::Pass: return "pass";
    case Action::Replace: return "project";
    case Action::Omit: return "omit";
    case Action::Reply: return "reject";
    case Action::Unsupported: return "unsupported";
    default: return "malformed";
    }
}

class Replay {
    Route route;
    Session session;
    fs::path output;
    std::map<unsigned, unsigned> counts;
    std::ofstream ledger;
    bool failed{};

    void save(Frame frame) {
        auto path = output / name(frame.id, ++counts[frame.id]);
        std::ofstream file(path, std::ios::binary);
        file.write(frame.body.data(), static_cast<std::streamsize>(frame.body.size()));
        if (!file) throw std::runtime_error("cannot write " + path.string());
        ledger << ',' << path.filename().string() << ',' << *Sha256Lowercase(frame.body);
    }

    void saveFramed(std::string_view bytes) {
        auto frame = Frame::primary(bytes);
        if (!frame) throw std::runtime_error("invalid projected header");
        save(*frame);
    }

public:
    Replay(Route selected, const std::shared_ptr<const Definitions>& definitions,
           const std::shared_ptr<magicstar::TranslationCache>& cache, fs::path directory)
        : route(selected), session(route, definitions, Sha256Lowercase, cache), output(std::move(directory)) {
        if (!fs::create_directories(output)) throw std::runtime_error("use a fresh output directory");
        ledger.open(output / "packets.csv");
        if (!ledger) throw std::runtime_error("cannot write packet ledger");
        ledger << "direction,source,source_sha256,action,output,output_sha256\n";
    }

    void login() {
        auto input = syntheticLogin(route.client);
        if (session.receive(input) != Action::Replace || input != syntheticLogin(route.host))
            throw std::runtime_error("version-prefix mismatch");
    }

    void outgoing(unsigned id, unsigned index, const std::string& bytes) {
        const Frame source{id, bytes};
        auto publication = session.prepare(source);
        const auto action = publication.packet.action;
        for (const auto& pending : publication.before) {
            ledger << "down," << name(id, index) << ',' << *Sha256Lowercase(bytes) << ",prefix";
            saveFramed(pending);
            ledger << '\n';
        }
        ledger << "down," << name(id, index) << ',' << *Sha256Lowercase(bytes) << ',' << describe(action);
        if (action == Action::Pass || action == Action::Replace) {
            if (action == Action::Pass) save(source);
            else saveFramed(publication.packet.bytes);
            session.sent(id, publication);
        } else {
            ledger << ",,";
            if (action != Action::Omit) failed = true;
        }
        ledger << '\n';
    }

    void incoming(unsigned id, const fs::path& root) {
        auto body = load(root / std::to_string(route.client) / name(id));
        auto frame = Frame::encode(id, body);
        const auto action = session.receive(frame);
        const auto wire = Frame::primary(frame);
        const bool valid = (action == Action::Replace || action == Action::Pass) && wire && wire->id == id;
        // Pre-766 clients lack several camera fields and do not emit the same
        // collision flag. Their movement fixtures have separate semantic tests.
        const bool compare = id != 144 || route.client >= 766;
        const bool matches = valid && (!compare || wire->body == load(root / std::to_string(route.host) / name(id)));
        if (!matches) failed = true;
        ledger << "up," << name(id) << ',' << *Sha256Lowercase(body) << ','
               << (matches ? compare ? "match" : "project" : "mismatch") << ",,";
        if (valid) ledger << *Sha256Lowercase(wire->body);
        ledger << '\n';
    }

    bool complete() const {
        return !failed && counts.contains(11) && counts.contains(49) && counts.contains(58) &&
            counts.contains(80) && counts.contains(148) && counts.contains(47) &&
            counts.contains(162) && counts.at(162) == 1;
    }
};

} // namespace

int main(int argc, char** argv) try {
    if (argc == 6 && std::string_view(argv[1]) == "--bootstrap") {
        const int host = std::stoi(argv[2]);
        const auto body = load(fs::path(argv[3]) / name(162));
        const auto world = load(fs::path(argv[3]) / name(11));
        const auto definitions = magicstar::native::loadDefinitions(argv[4], argv[4]);
        if (!definitions || definitions->items.empty()) throw std::runtime_error("missing definitions");
        const fs::path directory(argv[5]);
        if (!fs::create_directory(directory)) throw std::runtime_error("expected a new bootstrap directory");
        unsigned failures = 0;
        const auto project = [&](int protocol) {
            const Route route{host, protocol};
            const auto items = ItemTable::prepare(route, body, Sha256Lowercase);
            if (!items.binding || items.body.empty()) {
                std::cerr << protocol << " unsupported registry\n";
                ++failures;
                return;
            }
            AnnouncedPlayer player;
            const auto game = startGame(route, world, items.body, definitions, player);
            const auto frame = Frame::primary(game.bytes);
            if (game.action != Action::Replace || !frame || frame->id != 11 || !player.runtime) {
                std::cerr << protocol << " rejected StartGame " << describe(game.action) << '\n';
                ++failures;
                return;
            }
            const auto target = directory / std::to_string(protocol);
            fs::create_directory(target);
            const auto write = [&](unsigned id, std::string_view bytes) {
                std::ofstream file(target / name(id), std::ios::binary);
                file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
                file.close();
                if (!file || bytes.empty()) throw std::runtime_error("could not write bootstrap packet");
            };
            write(11, frame->body);
            if (const auto* legacy = Items120::get(protocol)) write(162, legacy->components);
            else if (route.embeddedItems()) write(162, legacyComponents(*definitions, *items.binding));
            else write(162, items.body);
            std::cout << protocol << ',' << (route.embeddedItems() ? "embedded" : "registry")
                      << ',' << items.binding->size() << ',' << Sha256Lowercase(items.body).value() << '\n';
        };
        for (int client : magicstar::kP120Protocols) project(client);
        for (int client : magicstar::packet_adapters::kP121SupportedProtocols) project(client);
        for (int client : clients26) project(client);
        return failures ? 1 : 0;
    }
    const bool clients120 = argc == 7 && std::string_view(argv[6]) == "--1.20";
    if (argc != 6 && !clients120) {
        std::cerr << "backend_replay HOST_PROTOCOL SERVER_SAMPLES CLIENT_INPUTS DEFINITIONS OUTPUT [--1.20]\n";
        std::cerr << "backend_replay --bootstrap HOST_PROTOCOL SERVER_SAMPLES DEFINITIONS_DIR OUTPUT\n";
        return 2;
    }
    const int host = std::stoi(argv[1]);
    if (!Route{host, 712}.known()) throw std::runtime_error("unknown host protocol");
    const fs::path source(argv[2]);
    const fs::path input(argv[3]);
    const fs::path blocks(argv[4]);
    const auto tables = blocks.parent_path();
    if (blocks.filename() != "start-game.definitions" || !fs::is_regular_file(blocks) ||
        !fs::is_regular_file(tables / "legacy-item-components.bin"))
        throw std::runtime_error("expected start-game.definitions and legacy-item-components.bin together");
    auto definitions = magicstar::native::loadDefinitions(tables, tables);
    if (!definitions || definitions->items.empty())
        throw std::runtime_error("expected pinned definitions and legacy-item-components.bin in the same directory");
    auto cache = std::make_shared<magicstar::TranslationCache>(24U * 1024U * 1024U);
    unsigned failures = 0;
    auto run = [&](int client) {
        Replay replay({host, client}, definitions, cache, fs::path(argv[5]) / std::to_string(client));
        auto send = [&](unsigned id, unsigned index = 1) {
            replay.outgoing(id, index, load(source / name(id, index)));
        };
        send(143);
        replay.login();
        for (unsigned id : {2, 6, 7}) if (fs::is_regular_file(source / name(id))) send(id);
        // Inventory restored from a saved player can precede StartGame.
        const auto early = source / "reconnect";
        if (fs::is_directory(early)) {
            for (unsigned i = 1; fs::is_regular_file(early / name(50, i)); ++i)
                replay.outgoing(50, i, load(early / name(50, i)));
            replay.outgoing(30, 1, load(early / name(30)));
        }
        for (unsigned id : {124, 63, 10, 344, 313, 337, 11, 165, 162, 43, 60, 59, 188,
                            187, 72, 122, 119, 160, 198, 320, 338, 29, 145, 302, 49, 48, 52, 76,
                            45, 121, 58, 174, 123, 39, 314, 70, 42, 199, 13, 111, 172, 21, 25, 27, 161}) {
            if (fs::is_regular_file(source / name(id))) send(id);
        }
        for (unsigned id : {38, 67, 74, 107, 108, 112, 138, 308}) {
            for (unsigned i = 1; i <= 16 && fs::is_regular_file(source / name(id, i)); ++i) send(id, i);
        }
        send(49, 5);
        replay.incoming(144, input);
        replay.incoming(30, input);
        send(80);
        if (fs::is_regular_file(source / name(44))) send(44);
        replay.incoming(147, input);
        if (fs::is_regular_file(source / name(65))) send(65);
        send(148);
        replay.incoming(47, input);
        send(47);
        // Extra windows have different recipe IDs. Keep the recorded purchase
        // above paired with its original merchant, then replay offers alone.
        const auto offers = source / "offers";
        if (fs::is_directory(offers)) {
            const auto count = std::distance(fs::directory_iterator(offers), fs::directory_iterator{});
            if (count < 1 || count > 98) throw std::runtime_error("expected 1 to 98 extra trade samples");
            for (unsigned i = 2; i <= static_cast<unsigned>(count) + 1; ++i)
                replay.outgoing(80, i, load(offers / name(80, i)));
        }
        if (!replay.complete()) ++failures;
        std::cout << host << ',' << client << ',' << (replay.complete() ? "projected" : "incomplete") << '\n';
    };
    if (clients120) {
        for (int client : magicstar::kP120Protocols) run(client);
    } else {
        for (int client : magicstar::packet_adapters::kP121SupportedProtocols) run(client);
        for (int client : clients26) run(client);
    }
    return failures ? 1 : 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 2;
}
