#include "MagicStar/Native/OfflineLogin.h"
#include "MagicStar/Native/OfflineAccounts.h"
#include "MagicStar/Native/P121WindowsLogin.h"

#include <array>
#include <barrier>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace magicstar::tests {
namespace {
using namespace native;
using namespace std::string_literals;
using Status = ProfileStatus;
using Saved = RememberStatus;
namespace fs = std::filesystem;

const std::string self = "33a01a05-65c7-4d26-8bf4-000000000001";
const std::string uuid = "36f9f589-9a36-35b5-a2db-4c5655c82b1e";
const std::string xuid = "10799783341309477835";
const std::string selfB = "33a01a05-65c7-4d26-8bf4-000000000002";
const std::string uuidB = "ce6231f1-f57d-3054-b039-0842ceab54fd";
const std::string xuidB = "11082792849758903980";
const std::string account = "2535999999990001";
const std::string other = "2535999999990002";

void requireOffline(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

std::string contents(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

void policyAndRecovery(const fs::path& path) {
    for (int protocol : {0, 685, 2193, 2225, 2260})
        requireOffline(decideOfficialProfile(protocol, 0, false, ClientRecord::Unbound) == Status::Native,
                       "first migration escaped forwarded 2259");
    for (int auth : {1, 2, -1, 3}) {
        requireOffline(decideOfficialProfile(2259, auth, false, ClientRecord::Unbound) == Status::Native &&
                       decideOfficialProfile(2259, auth, true, ClientRecord::OtherAccount) == Status::Native,
                       "non-Full login migrated or restored");
    }
    requireOffline(decideOfficialProfile(2259, 0, false, ClientRecord::Missing) == Status::Native &&
                   decideOfficialProfile(2259, 0, false, ClientRecord::OtherAccount) == Status::Conflict &&
                   decideOfficialProfile(2259, 0, true, ClientRecord::OtherAccount) == Status::Restore &&
                   decideOfficialProfile(2259, 0, false, ClientRecord::Unbound) == Status::Bind,
                   "official migration policy mismatch");

    const std::string upper = "{33A01A05-65C7-4D26-8BF4-000000000001}";
    const std::string compact = "33a01a0565c74d268bf4000000000001";
    for (auto const& id : {self, upper, compact, "{" + compact + "}", "URN:UUID:" + self})
        requireOffline(normalizeOfflineId(id) == compact && canonicalOfflineId(id) == self, "UUID spelling mismatch");
    for (auto const& id : {"["+self+"]", self+"!", "z"+compact, "00000000000000000000000000000000"s})
        requireOffline(normalizeOfflineId(id).empty(), "malformed UUID aliased another client");
    OfflineAccounts accounts(path);
    requireOffline(accounts.resolveOfficial(2259, 0, self, account).status == Status::Native && !fs::exists(path),
                   "missing client wrote a record");
    requireOffline(accounts.remember(upper, xuid, uuid) == Saved::Recorded &&
                   contents(path) == "#v2\n" + self + "\t" + xuid + "\t" + uuid + "\t\n",
                   "record was not persisted in canonical v2 format");
    requireOffline(accounts.remember(selfB, xuidB, uuid) == Saved::Conflict &&
                   accounts.remember(selfB, xuidB, uuidB) == Saved::Recorded, "UUID ownership not unique");
    for (int protocol : {0, 2193, 2225})
        requireOffline(accounts.resolveOfficial(protocol, 0, self, account).uuid.empty(), "unrelated Full migrated");
    requireOffline(accounts.resolveOfficial(2259, 1, self, account).uuid.empty(), "Guest migrated");
    const auto first = accounts.resolveOfficial(2259, 0, compact, account);
    requireOffline(first.status == Status::Bind && first.uuid == uuid, "first binding failed");
    const auto persisted = contents(path);
    const auto conflict = accounts.resolveOfficial(2259, 0, self, other);
    requireOffline(conflict.status == Status::Conflict && conflict.uuid.empty(), "bound profile was taken over");
    OfflineAccounts reloaded(path);
    for (auto const& client : {self, selfB, std::string{}}) {
        const auto restored = reloaded.resolveOfficial(2259, 0, client, account);
        requireOffline(restored.status == Status::Restore && restored.uuid == uuid, "XUID lost precedence");
    }
    requireOffline(reloaded.resolveOfficial(2225, 0, "", account).uuid == uuid &&
                   reloaded.resolveOfficial(2259, 1, self, account).uuid.empty(), "Full recovery changed");
    requireOffline(reloaded.remember(self, xuid, uuid) == Saved::Unchanged &&
                   reloaded.resolveOfficial(2259, 0, self, account).uuid == uuid && contents(path) == persisted,
                   "offline reconnect lost the shared bound UUID");
    requireOffline(reloaded.resolveOfficial(2259, 0, selfB, other).uuid == uuidB &&
                   reloaded.resolveOfficial(2259, 0, selfB, account).uuid == uuid, "second client rebound the first XUID");
}

void sharedNames(const fs::path& dir) {
    using Local = OfflineAccounts::LocalProfile;
    const Local a{xuid, uuid};
    const Local b{xuidB, uuidB};
    const auto path = dir / "names" / "offline-accounts.tsv";
    const auto names = path.parent_path() / "offline-names.tsv";
    OfflineAccounts store(path);
    requireOffline(store.remember(self, xuid, uuid) == Saved::Recorded &&
                   store.remember(selfB, xuidB, uuidB) == Saved::Recorded, "name setup failed");
    const auto original = contents(path);
    const auto first = store.shareOfflineName("Same Player", a);
    const auto alias = store.shareOfflineName("same player", b);
    requireOffline(first && first->xuid == xuid && alias && alias->xuid == xuid && alias->uuid == uuid &&
                   contents(path) == original, "same name did not keep the first account or changed Full records");
    requireOffline(!store.shareOfflineName("Same Player", {xuid, uuidB}) &&
                   !store.shareOfflineName("Same Player", {xuidB, uuid}),
                   "inconsistent XUID and UUID pair accepted");
    const auto saved = contents(names);
    OfflineAccounts reloaded(path);
    const auto again = reloaded.shareOfflineName("SAME PLAYER", b);
    requireOffline(again && again->xuid == xuid && again->uuid == uuid && contents(names) == saved,
                   "same name changed after restart");
    const auto otherName = reloaded.shareOfflineName("Different", b);
    requireOffline(otherName && otherName->xuid == xuidB && otherName->uuid == uuidB,
                   "unrelated offline player shared a profile");
    const auto fallback = reloaded.shareOfflineName("Offline1234", a);
    const auto otherFallback = reloaded.shareOfflineName("Offline1234", b);
    requireOffline(fallback && otherFallback && fallback->uuid == uuid && otherFallback->uuid == uuidB,
                   "generated placeholder names matched");
    requireOffline(!reloaded.shareOfflineName("Bad", {account, uuid}) &&
                   !reloaded.shareOfflineName("Bad", {xuid, "bad"}), "non-local profile allowed");
    requireOffline(reloaded.resolveOfficial(2259, 0, self, account).uuid == uuid,
                   "original verified account binding failed");
    const auto guarded = reloaded.shareOfflineName("Same Player", b);
    const auto reverse = reloaded.shareOfflineName("Different", a);
    requireOffline(guarded && guarded->uuid == uuidB && reverse && reverse->uuid == uuid &&
                   reloaded.resolveOfficial(2259, 0, selfB, other).uuid == uuidB,
                   "nickname offered a path to a bound account or affected official migration");

    const auto separate = dir / "persist-names";
    fs::create_directory(separate);
    const auto table = separate / "offline-names.tsv";
    OfflineAccounts retry(separate / "offline-accounts.tsv");
    const auto row = "profile\t" + xuid + "\t" + uuid + "\r\n";
    for (const auto& bad : {""s, "#v1\nbroken\n"s, "#v1\n" + row + row, "#v1\n" + row + "not-a-row\n",
                             "#v1\nprofile\t" + account + "\t" + uuid + "\n"}) {
        std::ofstream(table, std::ios::binary) << bad;
        requireOffline(!retry.shareOfflineName("Profile", b) && contents(table) == bad,
                       "invalid name table trusted or overwritten");
    }
    std::ofstream(table, std::ios::binary) << "#v1\r\n" << row;
    const auto imported = retry.shareOfflineName("Profile", b);
    requireOffline(imported && imported->uuid == uuid && imported->xuid == xuid, "preloaded profile not restored");
    fs::create_directory(separate / "offline-names.tsv.tmp");
    requireOffline(!retry.shareOfflineName("Unsaved", a), "write failure treated as a successful name claim");
    fs::rename(separate / "offline-names.tsv.tmp", separate / "blocked");
    const auto retried = retry.shareOfflineName("Unsaved", b);
    requireOffline(retried && retried->uuid == uuidB, "failed name write leaked into memory");
}

void concurrentNames(const fs::path& dir) {
    using Local = OfflineAccounts::LocalProfile;
    auto path = dir / "concurrent-names" / "offline-accounts.tsv";
    OfflineAccounts store(path);
    std::array<std::optional<Local>, 10> profiles;
    std::barrier start(static_cast<std::ptrdiff_t>(profiles.size()));
    std::vector<std::jthread> threads;
    for (std::size_t i = 0; i < profiles.size(); ++i) {
        threads.emplace_back([&, i] {
            start.arrive_and_wait();
            profiles[i] = store.shareOfflineName("Shared", i % 2 ? Local{xuid, uuid} : Local{xuidB, uuidB});
        });
    }
    threads.clear();
    const auto winner = OfflineAccounts(path).shareOfflineName("shared", {xuid, uuid});
    for (const auto& profile : profiles)
        requireOffline(profile && winner && profile->xuid == winner->xuid && profile->uuid == winner->uuid,
                       "concurrent claims for one name returned different profiles");
}

void concurrentBinding(const fs::path& dir) {
    for (bool sameAccount : {false, true}) {
        const auto path = dir / (sameAccount ? "one-xuid.tsv" : "one-client.tsv");
        OfflineAccounts store(path);
        requireOffline(store.remember(self, xuid, uuid) == Saved::Recorded &&
                       store.remember(selfB, xuidB, uuidB) == Saved::Recorded, "race setup failed");
        std::array<OfficialProfile, 12> outcomes{};
        std::barrier start(static_cast<std::ptrdiff_t>(outcomes.size()));
        std::vector<std::jthread> workers;
        for (std::size_t i = 0; i < outcomes.size(); ++i) {
            workers.emplace_back([&, i] {
                start.arrive_and_wait();
                outcomes[i] = store.resolveOfficial(2259, 0, sameAccount && i % 2 ? selfB : self,
                                                    sameAccount ? account : std::to_string(i + 1));
            });
        }
        for (auto& worker : workers) worker.join();
        OfflineAccounts reloaded(path);
        int wins = 0;
        for (std::size_t i = 0; i < outcomes.size(); ++i) {
            const auto& result = outcomes[i];
            const auto recovered = reloaded.resolveOfficial(0, 0, "", sameAccount ? account : std::to_string(i + 1));
            if (result.status == Status::Bind) ++wins;
            else requireOffline(result.status == (sameAccount ? Status::Restore : Status::Conflict),
                                "incorrect race outcome");
            requireOffline(result.uuid == recovered.uuid &&
                           (result.uuid.empty() == (result.status == Status::Conflict)), "uncommitted UUID escaped");
        }
        requireOffline(wins == 1, "concurrent binding did not have exactly one winner");
    }
}

void persistenceFailures(const fs::path& dir) {
    const auto path = dir / "retry.tsv";
    OfflineAccounts store(path);
    requireOffline(store.remember(self, xuid, uuid) == Saved::Recorded, "retry setup failed");
    const auto original = contents(path);
    auto staged = path;
    staged += ".tmp";
    fs::create_directory(staged);
    requireOffline(store.remember(self, xuid, uuid) == Saved::Unchanged, "unchanged record attempted a write");
    requireOffline(store.remember(selfB, xuidB, uuidB) == Saved::WriteFailed &&
                   store.resolveOfficial(2259, 0, selfB, account).status == Status::Native, "failed insert leaked");
    const auto failed = store.resolveOfficial(2259, 0, self, account);
    requireOffline(failed.status == Status::WriteFailed && failed.uuid.empty() && contents(path) == original &&
                   store.resolveOfficial(0, 0, "", account).uuid.empty(), "write failure changed memory or disk");
    fs::rename(staged, dir / "blocked-temp");
#if defined(_WIN32)
    const auto handle = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    requireOffline(handle != INVALID_HANDLE_VALUE, "could not lock old file");
    const auto blocked = store.resolveOfficial(2259, 0, self, account);
    CloseHandle(handle);
    requireOffline(blocked.status == Status::WriteFailed && blocked.uuid.empty() && contents(path) == original &&
                   store.resolveOfficial(0, 0, "", account).uuid.empty(), "replace failure lost original file");
#endif
    requireOffline(store.remember(selfB, xuidB, uuidB) == Saved::Recorded &&
                   store.resolveOfficial(2259, 0, self, account).status == Status::Bind &&
                   OfflineAccounts(path).resolveOfficial(0, 0, "", account).uuid == uuid, "retry failed");
#if defined(_WIN32)
    OfflineAccounts unreadable(path);
    const auto exclusive = CreateFileW(path.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    requireOffline(exclusive != INVALID_HANDLE_VALUE, "could not deny reads");
    const auto unavailable = unreadable.resolveOfficial(2259, 0, self, account);
    CloseHandle(exclusive);
    requireOffline(unavailable.status == Status::Unavailable && unavailable.uuid.empty() &&
                   unreadable.resolveOfficial(0, 0, "", account).uuid == uuid, "read failure cached an empty file");
#endif
}

void malformedFiles(const fs::path& dir) {
    const auto row = self + "\t" + xuid + "\t" + uuid;
    const auto rowB = selfB + "\t" + xuidB + "\t" + uuidB;
    const auto good = "#v2\n" + row + "\t" + account + "\n";
    std::vector<std::string> cases{
        "", row + "\n", row + "\t\n", "#v1\n" + row + "\t\n", "#v2\n"+row+"\n", good+"\n",
        good+rowB+"\t\t\n", good+rowB+"\t"+account+"\n", good+row+"\t\n",
        good+self+"\t"+xuidB+"\t"+uuidB+"\t\n", good+selfB+"\t"+xuidB+"\t"+uuid+"\t\n",
        "#v2\n33A01A05-65C7-4D26-8BF4-000000000001\t1\t"+uuid+"\t\n",
        "#v2\n"+self+"\t1\t36F9F589-9A36-35B5-A2DB-4C5655C82B1E\t\n",
        "#v2\n"+self+"\t1\tinvalid\t\n", good+"broken\n"
    };
    for (std::string bad : {"0", "+1", "-1", "01", " 1", "1x", "18446744073709551616"}) {
        cases.push_back("#v2\n"+self+"\t"+bad+"\t"+uuid+"\t\n");
        cases.push_back("#v2\n"+row+"\t"+bad+"\n");
    }
    for (std::size_t i = 0; i < cases.size(); ++i) {
        const auto path = dir / ("bad-" + std::to_string(i) + ".tsv");
        std::ofstream(path, std::ios::binary) << cases[i];
        OfflineAccounts store(path);
        requireOffline(store.resolveOfficial(2259, 0, self, account).status == Status::Unavailable &&
                       store.remember(self, xuid, uuid) == Saved::Unavailable && contents(path) == cases[i],
                       "invalid or old file was partially loaded or overwritten");
    }
    requireOffline(canonicalXuid("18446744073709551615"), "uint64 maximum not accepted");
}

void proofLifetime(const fs::path& path) {
    struct Record {
        std::weak_ptr<int> peer;
        SessionIdentity identity{"owner", "token"};
        std::uint64_t sequence{};
        int protocol = 2259;
        LatestLoginState loginState = LatestLoginState::Forwarded;
        std::shared_ptr<OfflineLogin> offlineLogin = std::make_shared<OfflineLogin>();
        Packet const* decodedLogin{};
    };
    IngressConnections<int, Record> ledger;
    auto peer = std::make_shared<int>(1);
    Record record;
    int first{}, second{};
    auto packet = reinterpret_cast<Packet const*>(&first);
    record.decodedLogin = packet;
    for (int protocol : {589, 685, 819, 898, 1001, 2193, 2225, 2259, 9999}) {
        IngressConnections<int, Record> connections;
        auto perVersion = record;
        perVersion.protocol = protocol;
        IngressSelection<int> selection{protocol, connections.bind(peer, perVersion).value(), peer, record.identity};
        auto other = selection;
        other.protocol = protocol == 1001 ? 2259 : 1001;
        requireOffline(!consumeOfflineProof(connections, other, record.offlineLogin, packet),
                       "offline proof crossed protocols");
        const auto takeOnce = [&] { return consumeOfflineProof(connections, selection, record.offlineLogin, packet); };
        requireOffline(bool(takeOnce()) == (protocol != 2225 && protocol != 9999) && !takeOnce(),
                       "unsupported protocol or repeated proof");
    }
    OfflineAccounts store(path);
    requireOffline(store.remember(self, xuid, uuid) == Saved::Recorded &&
                   store.resolveOfficial(2259, 0, self, account).status == Status::Bind,
                   "bound reconnect setup failed");
    const auto proof = record.offlineLogin;
    std::memcpy(proof->identity.uuid, uuid.c_str(), uuid.size() + 1);
    std::memcpy(proof->identity.xuid, xuid.c_str(), xuid.size() + 1);
    proof->selfSignedId = self;
    IngressSelection<int> captured{2259, ledger.bind(peer, record).value(), peer, record.identity};
    PendingWindowsLogin<int> pending;
    const std::string frame(64, 'x');
    pending.prepare(frame, 1, captured);
    requireOffline(pending.take(frame, 1).sequence == captured.sequence && !pending.take(frame, 1).peer &&
                   !SupportsLegacyLoginUwp(2259), "2259 read did not correlate independently of UWP");
    const auto take = [&] { return consumeOfflineProof(ledger, captured, proof, packet); };
    requireOffline(!consumeOfflineProof(ledger, captured, proof, reinterpret_cast<Packet const*>(&second)),
                   "other packet consumed proof");
    const auto admitted = take();
    requireOffline(admitted && admitted->identity.uuid == uuid && !take(), "proof reused or lost");
    requireOffline(store.remember(admitted->selfSignedId, admitted->identity.xuid, admitted->identity.uuid) ==
                       Saved::Unchanged &&
                   store.resolveOfficial(2259, 0, selfB, account).uuid == admitted->identity.uuid,
                   "bound self-signed login and verified XUID diverged");
    auto* current = ledger.findUnique(captured);
    current->offlineLogin = std::make_shared<OfflineLogin>(*proof);
    requireOffline(!take(), "stale snapshot consumed replacement proof");
    current->offlineLogin = proof;
    current->loginState = LatestLoginState::Closing;
    requireOffline(!take(), "closing connection consumed proof");
    (void)ledger.eraseExact(captured);
    requireOffline(!take(), "removed connection consumed proof");
    const auto replacement = ledger.bind(peer, record);
    requireOffline(replacement && !take(), "old generation reused a proof on the same peer");
    captured.sequence = *replacement;
    captured.peer = std::make_shared<int>(2);
    requireOffline(!take(), "proof crossed peers");
}
} // namespace

void runOfflineAccountTests() {
    const auto dir = fs::temp_directory_path() /
        ("magicstar-offline-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    requireOffline(fs::create_directory(dir), "could not isolate account test files");
    policyAndRecovery(dir / "accounts.tsv");
    sharedNames(dir);
    concurrentNames(dir);
    concurrentBinding(dir);
    persistenceFailures(dir);
    malformedFiles(dir);
    proofLifetime(dir / "bound-reconnect.tsv");
}
} // namespace magicstar::tests
