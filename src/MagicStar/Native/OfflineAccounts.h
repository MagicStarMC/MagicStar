#pragma once

#include "MagicStar/Native/OfflineId.h"

#include <array>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#if defined(_WIN32)
#    include <Windows.h>
#endif

namespace magicstar::native {

enum class ProfileStatus { Native, Restore, Bind, Conflict, Unavailable, WriteFailed };
enum class ClientRecord { Missing, Unbound, OtherAccount };
enum class RememberStatus { Recorded, Unchanged, Unavailable, Conflict, WriteFailed };

struct OfficialProfile {
    ProfileStatus status;
    std::string uuid{};
};

// A zero forwardedProtocol means there was no matching forwarded login.
// Only a successful Full validation may call this policy. The XUID is
// authoritative even if the user changes clients after the first binding.
[[nodiscard]] constexpr ProfileStatus decideOfficialProfile(int forwardedProtocol, int authType,
                                                           bool knownXuid, ClientRecord client) noexcept {
    if (authType != 0) return ProfileStatus::Native;
    if (knownXuid) return ProfileStatus::Restore;
    if (forwardedProtocol != 2259 || client == ClientRecord::Missing) return ProfileStatus::Native;
    return client == ClientRecord::OtherAccount ? ProfileStatus::Conflict : ProfileStatus::Bind;
}

class OfflineAccounts {
    struct Record {
        std::string xuid, uuid, boundXuid;
    };

    struct Index {
        std::unordered_map<std::string, Record> clients;
        std::unordered_set<std::string> uuids;
        std::unordered_map<std::string, std::string> byXuid;

        bool insert(std::string self, Record record) {
            if (!uuids.emplace(record.uuid).second) return false;
            if (!record.boundXuid.empty() && !byXuid.emplace(record.boundXuid, record.uuid).second) return false;
            return clients.emplace(std::move(self), std::move(record)).second;
        }
    };

public:
    explicit OfflineAccounts(std::filesystem::path file) : mFile(std::move(file)) {}

    struct LocalProfile {
        std::string xuid, uuid;
    };

    // Only for already verified self-signed sessions without MagicStarAuth.
    // The first local profile owns the name. Aliases never become Full login evidence.
    [[nodiscard]] std::optional<LocalProfile> shareOfflineName(std::string_view name, LocalProfile incoming) {
        auto key = nameKey(name);
        if (key.empty()) return incoming;
        if (!validLocal(incoming)) return std::nullopt;
        std::scoped_lock lock(mMutex);
        if (!loadLocked()) return std::nullopt;
        const auto file = mFile.parent_path() / "offline-names.tsv";
        if (!mNames) {
            Names loaded;
            if (!readTable(file, "#v1", loaded, parseName)) return std::nullopt;
            mNames.emplace(std::move(loaded));
        }
        const auto found = mNames->find(key);
        // A display name must never be a new way into a Microsoft-bound save.
        for (auto const& [_, bound] : mIndex.byXuid)
            if (incoming.uuid == bound || (found != mNames->end() && found->second.uuid == bound)) return incoming;
        if (found != mNames->end()) {
            const auto& owner = found->second;
            if ((owner.xuid == incoming.xuid) != (owner.uuid == incoming.uuid)) return std::nullopt;
            return owner;
        }

        auto next = *mNames;
        next.emplace(std::move(key), incoming);
        if (!writeTable(file, [&](auto& out) {
            out << "#v1\n";
            for (auto const& [alias, profile] : next)
                out << alias << '\t' << profile.xuid << '\t' << profile.uuid << '\n';
        })) return std::nullopt;
        mNames->swap(next);
        return incoming;
    }

    // Only the original verified identity is eligible for official migration.
    [[nodiscard]] RememberStatus remember(std::string_view selfSignedId, std::string_view offlineXuid,
                                          std::string_view offlineUuid) {
        const auto self = canonicalOfflineId(selfSignedId);
        const auto uuid = canonicalOfflineId(offlineUuid);
        if (self.empty() || uuid.empty() || !canonicalXuid(offlineXuid)) return RememberStatus::Conflict;
        std::scoped_lock lock(mMutex);
        if (!loadLocked()) return RememberStatus::Unavailable;
        if (auto it = mIndex.clients.find(self); it != mIndex.clients.end()) {
            return it->second.xuid == offlineXuid && it->second.uuid == uuid
                ? RememberStatus::Unchanged : RememberStatus::Conflict;
        }
        auto next = mIndex;
        if (!next.insert(self, {std::string(offlineXuid), uuid, {}})) return RememberStatus::Conflict;
        return commitLocked(std::move(next)) ? RememberStatus::Recorded : RememberStatus::WriteFailed;
    }

    [[nodiscard]] OfficialProfile resolveOfficial(int forwardedProtocol, int authType,
                                                   std::string_view selfSignedId, std::string const& xuid) {
        if (authType != 0 || !canonicalXuid(xuid)) return {ProfileStatus::Native};
        std::scoped_lock lock(mMutex);
        if (!loadLocked()) return {ProfileStatus::Unavailable};
        const auto bound = mIndex.byXuid.find(xuid);
        const auto self = bound == mIndex.byXuid.end() ? canonicalOfflineId(selfSignedId) : std::string{};
        const auto it = mIndex.clients.find(self);
        const auto client = it == mIndex.clients.end() ? ClientRecord::Missing :
            it->second.boundXuid.empty() ? ClientRecord::Unbound : ClientRecord::OtherAccount;
        const auto action = decideOfficialProfile(forwardedProtocol, authType, bound != mIndex.byXuid.end(), client);
        if (action == ProfileStatus::Restore) return {action, bound->second};
        if (action != ProfileStatus::Bind) return {action};

        // UUID uniqueness was checked at insertion. Prepare all allocations
        // before replacing the file, then publish the complete index at once.
        OfficialProfile profile{action, it->second.uuid};
        auto next = mIndex;
        next.clients.at(self).boundXuid = xuid;
        next.byXuid.emplace(xuid, profile.uuid);
        if (!commitLocked(std::move(next))) return {ProfileStatus::WriteFailed};
        return profile;
    }

private:
    using Names = std::map<std::string, LocalProfile>;

    static std::string nameKey(std::string_view name) {
        if (name.empty() || name.size() > 63 || name.front() == ' ' || name.back() == ' ') return {};
        std::string key(name);
        for (auto& c : key) {
            if (static_cast<unsigned char>(c) < 32 || c == '\x7f') return {};
            if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        }
        // The verifier synthesizes OfflineNNNN from just four digits when no usable name exists.
        if (key.size() == 11 && key.starts_with("offline") && key.find_first_not_of("0123456789", 7) == key.npos)
            return {};
        return key;
    }

    static bool validLocal(const LocalProfile& profile) {
        std::uint64_t id{};
        if (!canonicalXuid(profile.xuid)) return false;
        std::from_chars(profile.xuid.data(), profile.xuid.data() + profile.xuid.size(), id);
        return (id >> 60 == 9 || id >> 60 == 10) && profile.uuid.size() == 36 &&
               profile.uuid[14] == '3' && canonicalOfflineId(profile.uuid) == profile.uuid;
    }

    static bool parseName(std::string_view line, Names& index) {
        const auto tab = line.find('\t');
        if (tab == line.npos) return false;
        auto key = nameKey(line.substr(0, tab));
        line.remove_prefix(tab + 1);
        const auto split = line.find('\t');
        if (key.empty() || split == line.npos) return false;
        LocalProfile profile{std::string(line.substr(0, split)), std::string(line.substr(split + 1))};
        return validLocal(profile) && index.emplace(std::move(key), std::move(profile)).second;
    }

    static bool parseRow(std::string_view line, Index& index) {
        std::array<std::string_view, 4> fields;
        for (auto& field : fields) {
            const auto tab = line.find('\t');
            if ((tab == line.npos) != (&field == &fields.back())) return false;
            field = line.substr(0, tab);
            if (tab != line.npos) line.remove_prefix(tab + 1);
        }
        const auto& [self, xuid, uuid, bound] = fields;
        if (self.size() != 36 || canonicalOfflineId(self) != self ||
            uuid.size() != 36 || canonicalOfflineId(uuid) != uuid ||
            !canonicalXuid(xuid) || (!bound.empty() && !canonicalXuid(bound))) return false;
        return index.insert(std::string(self), {std::string(xuid), std::string(uuid), std::string(bound)});
    }

    template<class Table, class Parse>
    static bool readTable(const std::filesystem::path& file, std::string_view header, Table& loaded, Parse parse) {
        std::error_code error;
        if (!std::filesystem::exists(file, error)) return !error;
        std::ifstream input(file, std::ios::binary);
        std::string line;
        if (!std::getline(input, line)) return false;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line != header) return false;
        while (std::getline(input, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (!parse(line, loaded)) return false;
        }
        return !input.bad() && input.eof();
    }

    bool loadLocked() {
        if (mLoaded) return true;
        Index loaded;
        if (!readTable(mFile, "#v2", loaded, parseRow)) return false;
        mIndex = std::move(loaded);
        mLoaded = true;
        return true;
    }

    template<class Write>
    static bool writeTable(const std::filesystem::path& file, Write write) {
        std::error_code error;
        if (!file.parent_path().empty()) std::filesystem::create_directories(file.parent_path(), error);
        if (error) return false;
        auto staged = file;
        staged += ".tmp";
        std::ofstream output(staged, std::ios::binary | std::ios::trunc);
        if (!output) return false;
        write(output);
        output.flush();
        if (!output) return false;
        output.close();
        if (!output) return false;
#if defined(_WIN32)
        return MoveFileExW(staged.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#else
        std::filesystem::rename(staged, file, error);
        return !error;
#endif
    }

    bool commitLocked(Index&& next) {
        if (!writeTable(mFile, [&](auto& output) {
            output << "#v2\n";
            for (const auto& [self, record] : next.clients)
                output << self << '\t' << record.xuid << '\t' << record.uuid << '\t' << record.boundXuid << '\n';
        })) return false;
        static_assert(std::is_nothrow_move_assignable_v<Index>);
        mIndex = std::move(next);
        return true;
    }

    std::mutex mMutex;
    bool mLoaded = false;
    std::filesystem::path mFile;
    Index mIndex;
    std::optional<Names> mNames;
};

} // namespace magicstar::native
