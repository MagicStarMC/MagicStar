#include "MagicStar/PacketAdapters/Common/LegacyDataStore.h"
#include "MagicStar/PacketAdapters/P2193/P2193DataDrivenUi.h"

#include <cstdint>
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

void appendString(std::string& body, std::string_view value) {
    packet_adapters::wire::appendVarUInt32(body, static_cast<std::uint32_t>(value.size()));
    body.append(value);
}

std::string storeUpdate(std::string_view store, std::string_view property,
                        std::string_view path, std::string_view value,
                        std::string_view counts = "\x40\x30\x20\x10\xfe\xff\xff\xff"sv) {
    std::string body;
    appendString(body, store);
    appendString(body, property);
    appendString(body, path);
    body.append(value);
    body.append(counts);
    return body;
}

void requireCompleteRequest(std::uint32_t id, const std::string& body) {
    using packet_adapters::ValidateP2193DataDrivenUiRequest;

    require(ValidateP2193DataDrivenUiRequest(id, body), "shared data-driven UI request must pass");
    for (std::size_t size = 0; size < body.size(); ++size) {
        require(!ValidateP2193DataDrivenUiRequest(id, std::string_view(body).substr(0, size)),
                "truncated data-driven UI request must be rejected");
    }
    require(!ValidateP2193DataDrivenUiRequest(id, body + '\0'),
            "trailing bytes in a data-driven UI request must be rejected");
}

void testLegacyDataStore() {
    using namespace packet_adapters;
    const auto change = "\1\1s\1p\x78\x56\x34\x12"s;
    const auto removal = "\2\1s"s;
    const auto update = storeUpdate("state", "prop", "", "\1\1"sv);
    const auto fixed = storeUpdate("state", "prop", "", "\1\0\0\0\1"sv);
    const auto nested = "\6\0\0\0\1\1k\5\0\0\0\3\0\0\0\0\1\0\0\0\1\3\0\0\0"s + std::string(8, '\0');
    const auto batch = "\3\0"s + update + change + nested + removal;
    const auto check = [](auto valid, int protocol, const std::string& body) {
        require(valid(protocol, body), "complete data store packet required");
        for (std::size_t i = 0; i < body.size(); ++i)
            require(!valid(protocol, std::string_view(body).substr(0, i)), "truncated store packet");
        require(!valid(protocol, body + '\0'), "trailing store data");
    };
    for (int protocol : {924, 944, 975, 1001}) {
        check(ValidateLegacyDataStoreBatch, protocol, batch);
        check(ValidateLegacyDataStoreUpdate, protocol, update);
        require(!ValidateLegacyDataStoreUpdate(protocol, fixed) &&
                !ValidateLegacyDataStoreBatch(protocol, "\1\0\0\0\0"s + fixed),
                "the legacy action and control tags are unsigned varints");
        for (auto scalar : {"\0\0\0\0\0\0\0\xf0\x7f"sv, "\1\2"sv, "\3\0"sv}) {
            const auto invalid = storeUpdate("s", "p", "", scalar);
            require(!ValidateLegacyDataStoreBatch(protocol, "\1\0"s + invalid) &&
                    !ValidateLegacyDataStoreUpdate(protocol, invalid), "invalid scalar");
        }
        require(!ValidateLegacyDataStoreBatch(protocol, "\2"s + removal + change + "\7\0\0\0"s) &&
                !ValidateLegacyDataStoreBatch(protocol, "\1\x82\0\1s"sv) &&
                !ValidateLegacyDataStoreBatch(protocol, "\1\1\1s\1p\xff\xff\xff\xff\0\0\0\0"sv),
                "a malformed action invalidates the whole batch");
        require(!ValidateLegacyDataStoreUpdate(protocol, update.substr(0, update.size() - 4) + "\xff\xff\xff\xff"s),
                "reserved path count");
    }
    for (int protocol : {898, 2193, 2225})
        require(!ValidateLegacyDataStoreBatch(protocol, batch) &&
                !ValidateLegacyDataStoreUpdate(protocol, update), "wrong data store route");
    std::string many = "\xf4\3"s;
    for (int i = 0; i < 500; ++i) many += removal;
    require(ValidateLegacyDataStoreBatch(944, many), "500 changes must fit");
    many[0] = static_cast<char>(0xf5);
    require(!ValidateLegacyDataStoreBatch(944, many + removal), "batch count limit");
}

void testLegacyScreens() {
    using namespace packet_adapters;
    constexpr auto plain = "\3abc\x78\x56\x34\x12\0"sv;
    constexpr auto bound = "\3abc\x78\x56\x34\x12\1\1\0\0\0"sv;
    constexpr auto close = "\1\x78\x56\x34\x12"sv;
    constexpr auto texture = "\4\1a\1b\1c\2\1b\1c\1\2\1"sv;
    for (int protocol : {924, 944, 975, 1001}) {
        std::string out;
        const auto project = [&](unsigned id, std::string_view body) {
            return ProjectLegacyDataDrivenScreen(protocol, id, body, out);
        };
        require(project(333, plain) && out == (protocol == 924 ? plain.substr(0, 4) : plain) &&
                project(334, "\0"sv) && out.size() == (protocol == 924 ? 0 : 1) &&
                project(335, "") && out.empty() && project(336, texture) && out == texture,
                "legacy screen, close-all, reload and texture messages");
        if (protocol == 924)
            require(!project(333, bound) && !project(334, close) && out == texture,
                    "924 must never turn targeted operations into global ones");
        else
            require(project(333, bound) && out == bound && project(334, close) && out == close,
                    "retain specific form and data instance");
        std::string longName;
        appendString(longName, std::string(501, 'x'));
        longName.append(5, '\0');
        require(!project(333, longName) && !project(334, "\2"sv) && !project(335, "\0"sv) &&
                !project(336, "\5"s + std::string(texture.substr(1))) &&
                !project(336, std::string(texture.substr(0, texture.size()-1)) + '\2') &&
                !project(336, "\4\0\0\0\xff\xff\xff\xff\x0f"sv), "invalid screen controls");
    }
}
} // namespace

void runP2193DataDrivenUiTests() {
    using namespace packet_adapters;
    testLegacyDataStore();
    testLegacyScreens();

    for (std::uint32_t id = 0; id <= 0x3ffU; ++id) {
        const bool request = id == 332 || id == 343;
        const bool notification = id == 330 || (id >= 333 && id <= 336);
        require(IsP2193DataDrivenUiRequest(id) == request &&
                    IsP2193DataDrivenUiNotification(id) == notification,
                "only verified data-driven UI IDs may use their corresponding direction");
    }
    require(!IsP2193DataDrivenUiRequest(332 | (1U << 10)) &&
                !IsP2193DataDrivenUiRequest(343 | (1U << 12)) &&
                !IsP2193DataDrivenUiNotification(330 | (1U << 10)),
            "packet routing must use an exact primary header");

    for (const auto value : {"\0\0\0\0\0\0\0\0\x80"sv, "\1\0"sv, "\1\1"sv, "\2\0"sv}) {
        requireCompleteRequest(332, storeUpdate("state", "property", "", value));
    }
    const std::string maxKey(1000, 'x');
    const std::string longKey(1001, 'x');
    std::string maxValue("\2");
    appendString(maxValue, std::string(5000, 'y'));
    std::string longValue("\2");
    appendString(longValue, std::string(5001, 'y'));
    requireCompleteRequest(332, storeUpdate(maxKey, maxKey, maxKey, maxValue));
    require(!ValidateP2193DataDrivenUiRequest(332, storeUpdate("", "property", "", "\1\1"sv)) &&
                !ValidateP2193DataDrivenUiRequest(332, storeUpdate("state", "", "", "\1\1"sv)) &&
                !ValidateP2193DataDrivenUiRequest(332, storeUpdate(longKey, "property", "", "\1\1"sv)) &&
                !ValidateP2193DataDrivenUiRequest(332, storeUpdate("state", longKey, "", "\1\1"sv)) &&
                !ValidateP2193DataDrivenUiRequest(332, storeUpdate("state", "property", longKey, "\1\1"sv)) &&
                !ValidateP2193DataDrivenUiRequest(332, storeUpdate("state", "property", "", longValue)),
            "store strings must use the validated byte limits");
    for (const auto invalid : {
             "\0\0\0\0\0\0\0\xf0\x7f"sv, "\0\0\0\0\0\0\0\xf8\x7f"sv,
             "\1\2"sv, "\3"sv, "\x81\0\1"sv,
         }) {
        require(!ValidateP2193DataDrivenUiRequest(332, storeUpdate("state", "property", "", invalid)),
                "store values must use a supported type and encoding");
    }
    for (const auto reserved : {"\xff\xff\xff\xff\0\0\0\0"sv, "\0\0\0\0\xff\xff\xff\xff"sv}) {
        require(!ValidateP2193DataDrivenUiRequest(332, storeUpdate("state", "property", "", "\1\1"sv, reserved)),
                "both reserved store counters must be rejected");
    }

    for (const auto reason : {"programmaticclose"sv, "programmaticcloseall"sv,
                              "clientcanceled"sv, "userbusy"sv, "invalidform"sv}) {
        for (const auto form : {"\0\0\0\0"sv, "\x80\0\0\0"sv, "\x67\x45\x23\x81"sv, "\xff\xff\xff\xff"sv}) {
            std::string body(form);
            appendString(body, reason);
            requireCompleteRequest(343, body);
            require(!ValidateP2193DataDrivenUiRequest(332, body) &&
                        !ValidateP2193DataDrivenUiRequest(334, body),
                    "a form acknowledgement must stay on its request route");
        }
    }
    require(!ValidateP2193DataDrivenUiRequest(343, "\0\0\0\0\2"sv) &&
                !ValidateP2193DataDrivenUiRequest(343, "\0\0\0\0\10UserBusy"sv) &&
                !ValidateP2193DataDrivenUiRequest(343, "\0\0\0\0\0"sv) &&
                !ValidateP2193DataDrivenUiRequest(343 | (1U << 10), "\0\0\0\0\10userbusy"sv),
            "form closure must use a known lowercase reason and the primary header");
}

} // namespace magicstar::tests
