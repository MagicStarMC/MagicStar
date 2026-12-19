// Windows C++20 + CNG. Inputs are two local, unframed 2225 ItemRegistry bodies.
#include "MagicStar/Native/PacketBodyDigest.h"
#include "MagicStar/PacketAdapters/P121/P121Bootstrap.h"
#include "MagicStar/PacketAdapters/P944/P944Registry.h"

#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace magicstar::packet_adapters;
using magicstar::native::Sha256Lowercase;
using Entry = detail::P2225ItemRegistryEntryView;
using Status = ItemRegistryStatus;

void require(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

std::string pinned(const char* path, std::string_view digest) {
    std::ifstream input(path, std::ios::binary);
    std::string bytes(detail::kP819AlternateNativeRegistryBytes, '\0');
    require(input.read(bytes.data(), bytes.size()).good() && input.peek() == EOF && !input.bad() &&
                Sha256Lowercase(bytes) == digest, "registry size or SHA-256 mismatch");
    return bytes;
}

std::vector<Entry> parse(std::string_view body) {
    std::vector<Entry> entries;
    require(detail::ReadP2225ItemRegistry(body, entries) == Status::Converted, "invalid item table");
    return entries;
}

void checkTarget(int protocol, std::string_view canonical, std::string_view alternate) {
    const auto layout = protocol == 944 ? Legacy924Or944::P944 : Legacy924Or944::P924;
    P944PreparedItemRegistry a, b;
    require(PrepareP944ItemRegistry(canonical, Sha256Lowercase, a, layout, protocol) == Status::Converted,
            "canonical order rejected");
    require(PrepareP944ItemRegistry(alternate, Sha256Lowercase, b, layout, protocol) == Status::Converted,
            "alternate order rejected");
    require(a.body == b.body && a.binding && b.binding, "different bodies or missing binding");
    const auto items = parse(a.body);
    for (const auto& binding : {a.binding, b.binding}) {
        require(binding->protocol() == protocol && binding->target() == layout &&
                    binding->size() == items.size(), "wrong binding or count");
        for (auto& entry : items) {
            auto* fact = binding->FindIncoming(entry.item_id);
            require(fact && fact->name == entry.name && binding->FindName(fact->source_id) == entry.name &&
                        binding->TargetId(fact->source_id) == entry.item_id, "non-invertible item binding");
        }
    }
    if (P121EmbedsItemRegistry(protocol)) {
        const auto* delta = detail::FindP121RegistryDelta(protocol);
        std::string first, second;
        require(delta && BuildP121EmbeddedItemRegistry(a.body, first, delta->componentBasedItems) == Status::Converted &&
                    BuildP121EmbeddedItemRegistry(b.body, second, delta->componentBasedItems) == Status::Converted &&
                    first == second, "embedded StartGame table differs");
    }
    const auto saved = b.binding;
    const auto reject = [&](const std::string& invalid) {
        require(PrepareP944ItemRegistry(invalid, Sha256Lowercase, b, layout, protocol) != Status::Converted &&
                    b.binding == saved && b.body == a.body, "invalid input published state");
    };
    auto rows = parse(alternate);
    std::string changed(alternate);
    changed[rows.front().name.data() - alternate.data()] ^= 1;
    reject(changed);
    changed.assign(alternate);
    changed[rows.front().name.data() + rows.front().name.size() + 2 - alternate.data()] ^= 1;
    require(parse(changed).size() == rows.size(), "component flag change must remain structurally valid");
    reject(changed);
    auto reshuffled = std::string(alternate.substr(0, rows[0].raw_entry.data() - alternate.data()));
    std::swap(rows[0], rows[1]);
    for (const auto& row : rows) reshuffled.append(row.raw_entry);
    require(reshuffled.size() == alternate.size(), "test permutation lost a record");
    reject(reshuffled);
    auto duplicate = std::string(alternate);
    duplicate.replace(rows[1].raw_entry.data() - alternate.data(), rows[1].raw_entry.size(), rows[0].raw_entry);
    reject(duplicate);
    reject(std::string(alternate.substr(0, alternate.size() - 1)));
    int digests = 0;
    const auto interrupted = [&](std::string_view raw) -> std::optional<std::string> {
        if (++digests == 2) return std::nullopt;
        return Sha256Lowercase(raw);
    };
    require(PrepareP944ItemRegistryWithDigest(alternate, interrupted, b, layout, protocol) == Status::Unsupported &&
                digests == 2 && b.binding == saved && b.body == a.body,
            "unavailable canonical digest must not publish a binding");
    const auto wrongCanonical = [&](std::string_view raw) {
        return Sha256Lowercase(raw == canonical ? std::string_view(changed) : raw);
    };
    require(PrepareP944ItemRegistryWithDigest(alternate, wrongCanonical, b, layout, protocol) == Status::Unsupported &&
                b.binding == saved && b.body == a.body, "wrong canonical digest must not publish a binding");
    std::cout << protocol << " items=" << items.size() << " bytes=" << a.body.size()
              << " sha256=" << Sha256Lowercase(a.body).value() << " OK\n";
}
} // namespace

int main(int argc, char** argv) try {
    require(argc == 3, "usage: CheckLegacyRegistry original.bin alternate.bin");
    auto canonical = pinned(argv[1], detail::kP944NativeItemRegistrySha256);
    auto alternate = pinned(argv[2], detail::kP819AlternateNativeRegistrySha256);
    const auto originalRows = parse(canonical), otherRows = parse(alternate);
    require(originalRows.size() == 2080 && otherRows.size() == originalRows.size(), "expected 2080 records");
    for (std::size_t i = 0; i < originalRows.size(); ++i) {
        const auto j = detail::kP819AlternateRecordInCanonicalOrder[i];
        require(originalRows[i].raw_entry == otherRows[j].raw_entry, "record bytes differ");
    }
    int failures = 0;
    auto test = [&](int protocol) {
        try {
            checkTarget(protocol, canonical, alternate);
        } catch (const std::exception& error) {
            std::cerr << protocol << ": " << error.what() << '\n';
            ++failures;
        }
    };
    for (int protocol : kP121SupportedProtocols) test(protocol);
    test(924);
    test(944);
    return failures;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
