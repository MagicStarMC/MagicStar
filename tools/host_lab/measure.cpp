// Two separate executables benchmark identical wire bodies, including the final
// owned frame. No BDS objects, sockets, tick simulation or live credentials.
#ifdef MAGICSTAR_BENCH_REFERENCE
#include "MagicStar/PacketAdapters/P944/P944ChunkDelivery.h"
#include "MagicStar/PacketAdapters/P944/P944Input.h"
#include "MagicStar/PacketAdapters/P944/P944Inventory.h"
#include "MagicStar/PacketAdapters/P2225/P2225PlayerMovement.h"
#else
#include "MagicStar/Translation/Actors.h"
#include "MagicStar/Translation/Movement.h"
#include "MagicStar/Translation/StackResponse.h"
#include "MagicStar/Translation/Terrain.h"
#endif
#include "MagicStar/Native/PacketBodyDigest.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
struct Allocations {
    std::size_t calls{};
    std::size_t bytes{};
};
// The benchmark is single-threaded. Count ordinary C++ allocations only.
Allocations* counting = nullptr;
}

void* operator new(std::size_t bytes) {
    if (counting) {
        ++counting->calls;
        counting->bytes += bytes;
    }
    if (auto* ptr = std::malloc(bytes ? bytes : 1)) return ptr;
    throw std::bad_alloc();
}
void* operator new[](std::size_t bytes) { return ::operator new(bytes); }
void operator delete(void* ptr) noexcept { std::free(ptr); }
void operator delete[](void* ptr) noexcept { std::free(ptr); }
void operator delete(void* ptr, std::size_t) noexcept { std::free(ptr); }
void operator delete[](void* ptr, std::size_t) noexcept { std::free(ptr); }

namespace {
using namespace magicstar::packet_adapters;
using magicstar::native::Sha256Lowercase;
namespace fs = std::filesystem;

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

std::string readBody(const fs::path& file) {
    std::ifstream in(file, std::ios::ate | std::ios::binary);
    if (!in || in.tellg() <= 0 || in.tellg() > 8 * 1024 * 1024)
        throw std::runtime_error("missing or oversize " + file.string());
    std::string body(static_cast<std::size_t>(in.tellg()), '\0');
    in.seekg(0);
    require(static_cast<bool>(in.read(body.data(), static_cast<std::streamsize>(body.size()))), "short read");
    return body;
}

std::string framed(unsigned id, std::string_view body) {
    std::string frame;
    frame.reserve(body.size() + 2);
    frame.push_back(static_cast<char>(id < 128 ? id : (id & 127) | 128));
    if (id >= 128) frame.push_back(static_cast<char>(id >> 7));
    frame.append(body);
    return frame;
}

constexpr int batch = 16;
constexpr int samples = 512;
template<typename Convert, typename Prepare>
std::string measure(const char* name, std::string_view input, Convert convert, Prepare prepare) {
    using Clock = std::chrono::steady_clock;
    prepare();
    const auto expected = convert(0);
    require(!expected.empty(), "missing output");
    std::array<double, samples> ns{};
    Allocations allocations;
    std::size_t materialized = 0;
    std::array<std::string, batch> outputs;
    for (auto& duration : ns) {
        prepare();
        counting = &allocations;
        const auto before = Clock::now();
        for (int i = 0; i < batch; ++i) outputs[i] = convert(i);
        const auto after = Clock::now();
        counting = nullptr;
        duration = std::chrono::duration<double, std::nano>(after - before).count() / batch;
        for (auto& out : outputs) {
            require(out == expected, "non-deterministic output");
            materialized += out.size();
            std::string{}.swap(out);
        }
    }
    std::sort(ns.begin(), ns.end());
    constexpr auto n = static_cast<double>(batch * samples);
    std::cout << name << ',' << ns[samples / 2] << ',' << ns[(samples * 95 + 99) / 100 - 1]
              << ',' << allocations.calls / n << ',' << allocations.bytes / n << ',' << materialized / n
              << ',' << *Sha256Lowercase(input) << ',' << *Sha256Lowercase(expected) << '\n';
    return expected;
}

#ifdef MAGICSTAR_BENCH_REFERENCE
std::optional<std::uint32_t> unusedBlock(std::uint32_t) {
    throw std::runtime_error("movement sample must not contain nested block actions");
}
#else
using namespace magicstar::translation;
std::string materialize(unsigned id, const std::string& body, Delivery delivery) {
    if (delivery.action == Action::Pass) return framed(id, body);
    require(delivery.action == Action::Replace, "input was not representable");
    return std::move(delivery.bytes);
}
#endif
} // namespace

int main(int argc, char** argv) try {
    if (argc != 7) throw std::runtime_error("expected HOST CLIENT NATIVE_SAMPLES CLIENT_INPUT SUBCHUNK REVERSE");
    const int host = std::stoi(argv[1]), client = std::stoi(argv[2]);
    const fs::path root(argv[3]);
    const auto movementFrame = framed(144, readBody(argv[4]));
    const auto chunk = readBody(argv[5]);
    const auto response = readBody(root / "148-01.bin");
    const auto delta = readBody(root / "111-01.bin");
    const auto noSetup = [] {};
    std::cout << "operation,p50_ns,p95_ns,allocations,allocated_bytes,frame_bytes,input_sha256,output_sha256\n";
#ifdef MAGICSTAR_BENCH_REFERENCE
    require(host == 2225 && client == 712, "reference implements the 2225-to-712 route only");
#else
    const Route route{host, client};
    require(route.known() && !route.native(), "expected a cross-version route");
    const BlockMap blocks{route};
    const auto table = ItemTable::prepare(route, readBody(root / "162-01.bin"), Sha256Lowercase);
    require(table.binding != nullptr, "unexpected item table");
    const Window window{};
    std::vector<std::uint32_t> ids;
    const StackScope scope{{*table.binding, blocks, PacketDirection::ClientToServer}, window, nullptr, nullptr, ids};
#endif

    const auto input = [&] {
        measure("movement-144", movementFrame, [&](int) {
            std::string frame = movementFrame;
#ifdef MAGICSTAR_BENCH_REFERENCE
            std::string output;
            require(ConvertP121PlayerAuthInputFrameToP2225(client, frame, output, {}, unusedBlock) ==
                    PlayerAuthInputConversionStatus::Converted, "reference movement");
            return output;
#else
            const auto status = movement(route, frame, scope);
            require(status == Action::Replace || status == Action::Pass, "movement");
            require(ids.empty(), "unexpected stack request");
            return frame;
#endif
        }, noSetup);
    };
    const auto inventory = [&] {
        measure("inventory-148", response, [&](int) {
            std::string output;
#ifdef MAGICSTAR_BENCH_REFERENCE
            const auto status = ConvertP2225ItemStackResponseToEarlyP121(client, response, output);
#else
            const auto status = TranslateStackResponse(host, client, response, output);
#endif
            require(status == P2225InventoryConversionStatus::Converted, "stack response");
            require(client != 712 || output.size() == 28, "expected the 28-byte 712 sample");
            return framed(148, output);
        }, noSetup);
    };
    const auto broadcast = [&] {
        measure("actor-delta-111", delta, [&](int) {
#ifdef MAGICSTAR_BENCH_REFERENCE
            std::string output;
            require(convertP2225MoveActorDeltaToP1001(delta, output) == PlayerMovementConversionStatus::Converted,
                    "reference delta");
            return framed(111, output);
#else
            return materialize(111, delta, actorDelta(route, delta));
#endif
        }, noSetup);
    };
    const auto terrainCases = [&] {
#ifdef MAGICSTAR_BENCH_REFERENCE
        measure("subchunk-174", chunk, [&](int) {
            std::string output;
            require(ConvertP2225SubChunkToP121(client, chunk, output) == P2225ChunkConversionStatus::Converted,
                    "reference subchunk");
            return framed(174, output);
        }, noSetup);
#else
        const auto project = [&](magicstar::TranslationCache* cache) {
            return materialize(174, chunk, terrain(route, {174, chunk}, blocks, cache));
        };
        const auto plain = measure("subchunk-174", chunk, [&](int) { return project(nullptr); }, noSetup);
        constexpr auto budget = 24U * 1024U * 1024U;
        magicstar::TranslationCache hits(budget);
        require(project(&hits) == plain && hits.entryCount() > 0, "need nonempty, cacheable subchunk storage");
        const auto hot = measure("subchunk-hit", chunk, [&](int) { return project(&hits); }, noSetup);
        std::array<std::unique_ptr<magicstar::TranslationCache>, batch> misses;
        const auto cold = measure("subchunk-miss", chunk, [&](int i) { return project(misses[i].get()); }, [&] {
            for (auto& cache : misses) cache = std::make_unique<magicstar::TranslationCache>(budget);
        });
        require(cold == plain && hot == plain, "cache changed output");
#endif
    };
    if (std::stoi(argv[6]) % 2) {
        terrainCases(); broadcast(); inventory(); input();
    } else {
        input(); inventory(); broadcast(); terrainCases();
    }
    return 0;
} catch (const std::exception& ex) {
    counting = nullptr;
    std::cerr << ex.what() << '\n';
    return 1;
}
