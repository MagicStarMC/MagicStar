#include "MagicStar/Native/HookControlOperation.h"
#include "MagicStar/Native/P121WindowsLogin.h"
#include "MagicStar/Native/ResidentHooks.h"
#include "MagicStar/Runtime/CallbackGate.h"
#include "MagicStar/Runtime/DisconnectDiagnostics.h"
#include "MagicStar/Runtime/P120Protocol.h"

#include <atomic>
#include <latch>
#include <stdexcept>
#include <thread>
#include <utility>

namespace magicstar::tests {
namespace {

void require(bool condition, char const* message) {
    if (!condition) throw std::runtime_error(message);
}

void testDisconnectDiagnostics() {
    using namespace std::chrono_literals;
    using Time = DisconnectDiagnostics::Time;
    struct Record {
        std::uint64_t sequence;
        int protocol;
        std::optional<Time> boundAt;
    };

    DisconnectDiagnostics ticks;
    const Time start{};
    Record early{1, 1001, start};
    auto sample = ticks.close(early, start + 8ms);
    require(sample && sample->tickAgeMs == -1 && sample->durationMs == 8, "no tick sample before first tick");
    require(!ticks.tick(start) && !ticks.tick(start + 249ms), "short intervals must not warn");

    Record native{11, 2225, start};
    Record newer{6, 2259, start + 100ms};
    require(ticks.tick(start + 499ms) == 250, "warn at the threshold");
    require(!ticks.tick(start + 899ms), "rate-limit repeated warnings");
    sample = ticks.close(newer, start + 920ms);
    require(sample && sample->protocol == 2259 && sample->sequence == 6 && sample->durationMs == 820 &&
            sample->tickAgeMs == 21 && sample->recentTickGapMs == 400, "capture latest suppressed gap");
    require(!ticks.close(newer, start + 921ms), "teardown re-entry must not duplicate a close");
    sample = ticks.close(native, start + 965ms);
    require(sample && sample->protocol == 2225 && sample->sequence == 11 && sample->durationMs == 965 &&
            sample->tickAgeMs == 66 && sample->recentTickGapMs == 400, "two independent closes 45 ms apart");

    Record rejoined{12, 2225, start + 1s};
    sample = ticks.close(rejoined, start + 1300ms);
    require(sample && sample->durationMs == 300 && sample->recentTickGapMs == 0 &&
            sample->tickAgeMs == 401, "a previous generation's gap must not be attributed to a reconnect");
    Record old{2, 685, start};
    sample = ticks.close(old, start + 10899ms);
    require(sample && !sample->recentTickGapMs && sample->tickAgeMs == 10000, "expire stale gaps");
    require(ticks.tick(start + 10899ms) == 10000, "warn again after cooldown");
    ticks = {};
    require(!ticks.tick(start + 1h), "first tick after idle must not report a gap");
}

void testCloseRacingAnEnteredListener() {
    CallbackGate gate;
    const auto registration = gate.prepare();
    require(gate.activate(registration), "prepared registration must activate");
    std::latch entered(1);
    std::latch finish(1);
    bool completed = false;
    std::jthread worker([&] {
        auto callback = gate.tryEnter();
        auto moved = std::move(callback);
        entered.count_down();
        finish.wait();
        completed = moved && !callback;
    });
    entered.wait();
    auto closedWhileBusy = gate.tryCloseWhenIdle();
    bool openAfterRetry;
    {
        auto nested = gate.tryEnter();
        openAfterRetry = static_cast<bool>(nested);
        gate.close();
    }
    const auto enteredAfterClose = static_cast<bool>(gate.tryEnter());
    const auto drainedWhileBusy = gate.tryCloseWhenIdle();
    finish.count_down();
    worker.join();

    require(!closedWhileBusy && openAfterRetry, "busy disable must leave new work admissible");
    require(!enteredAfterClose && !drainedWhileBusy, "server stop must close admission before work drains");
    require(completed && gate.tryCloseWhenIdle(), "the moved lease must keep work admitted until its release");
}

void testRetiredListenerSnapshot() {
    CallbackGate gate;
    const auto previous = gate.prepare();
    require(gate.activate(previous), "initial callback generation should activate");
    auto staleListener = [&gate, previous] { return static_cast<bool>(gate.tryEnter(previous)); };
    require(staleListener(), "registered listener should run");
    require(gate.tryCloseWhenIdle(), "idle listener registration should close");
    const auto next = gate.prepare();
    require(gate.activate(next) && gate.ownsRegistration(next), "fresh registration must open");
    require(static_cast<bool>(gate.tryEnter(next)), "the new registration admits listeners");
    require(!staleListener(), "an older dispatch snapshot must stay closed after re-enable");
    require(!gate.ownsRegistration(previous), "old stop events must stay stale after re-enable");
}

void testStopDuringSetup() {
    CallbackGate gate;
    const auto registration = gate.prepare();
    require(gate.ownsRegistration(registration), "stop must recognize a prepared registration");
    require(!gate.tryEnter() && !gate.tryEnter(registration), "partially installed hooks must delegate");
    gate.close();
    require(!gate.activate(registration) && !gate.ownsRegistration(registration) && gate.wasPrepared(),
            "a stale enable cannot reopen the gate after the server stop event");
}

void testLoginFrameOwnership() {
    native::PendingWindowsLogin<int> pending;
    IngressSelection<int> route{819, 42, std::make_shared<int>(1), {"owner", "generation"}};
    const std::string frame(64, 'a');
    const auto copy = frame;
    pending.prepare(frame, 1, route);
    auto accepted = pending.take(frame, 1);
    require(SameIngressPeer(accepted.peer, route.peer) && accepted.sequence == 42 &&
            accepted.protocol == 819 && accepted.connection_identity == route.connection_identity,
            "prepared login must retain the exact selection");
    require(!pending.take(frame, 1).peer, "the same login cannot be consumed twice");
    pending.prepare(frame, 1, route);
    require(!pending.take(copy, 1).peer && !pending.take(frame, 1).peer,
            "matching bytes in another buffer must consume and invalidate the pending read");
    pending.prepare(frame, 1, route);
    require(!pending.take(frame, 0).peer, "a different cursor is not this read");
    pending.prepare(frame, 1, route);
    require(!pending.take(std::string_view(frame).substr(0, 63), 1).peer, "a partial view cannot match");
    pending.prepare(frame, 1, route);
    pending.clear();
    require(!pending.take(frame, 1).peer, "another receive retires an unconsumed login");
    route.protocol = 898;
    pending.prepare(frame, 1, route);
    auto windows = pending.take(frame, 1);
    require(windows.protocol == 898 && SameIngressPeer(windows.peer, route.peer) &&
            !pending.take(frame, 1).peer, "898 must consume only its own prepared login");
    windows = {};
    for (int protocol : kP120Protocols) {
        route.protocol = protocol;
        pending.prepare(frame, 1, route);
        auto captured = pending.take(frame, 1);
        require(captured.protocol == protocol && SameIngressPeer(captured.peer, route.peer) &&
                !pending.take(frame, 1).peer,
                "registered 1.20 Windows login must be consumed exactly once");
    }
    for (int protocol : packet_adapters::kP121SupportedProtocols) {
        route.protocol = protocol;
        pending.prepare(frame, 1, route);
        auto captured = pending.take(frame, 1);
        require(captured.protocol == protocol && SameIngressPeer(captured.peer, route.peer) &&
                !pending.take(frame, 1).peer, "registered Windows login must be consumed exactly once");
    }
    for (int protocol : {924, 944, 975, 1001, 2168, 2193, 2259}) {
        route.protocol = protocol;
        pending.prepare(frame, 1, route);
        require(pending.take(frame, 1).protocol == protocol && !pending.take(frame, 1).peer &&
                !native::SupportsLegacyLoginUwp(protocol), "modern login ownership changed platform");
    }
    for (int protocol : {617, 623, 684, 687, 799, 820, 897, 899, 2225}) {
        route.protocol = protocol;
        pending.prepare(frame, 1, route);
        require(!pending.take(frame, 1).peer, "other protocols remain native");
    }
    route.protocol = 818;
    pending.prepare(frame, 1, route);
    accepted = {};
    route.peer.reset();
    require(!pending.take(frame, 1).peer, "pending work must not keep a closed peer alive");
}

void testLoginPlatformScope() {
    using Scope = native::LoginPlatformScope;
    int request = 0, otherRequest = 0;
    require(!packet_adapters::IsP1219xProtocol(898), "898 must keep its own framing and disconnect layout");
    for (int protocol : {684, 687, 799, 820, 897, 899, 924, 2225}) {
        Scope scope(protocol);
        require(!Scope::translatesUwp(&request), "unexpected UWP platform route");
    }
    for (int protocol : packet_adapters::kP121SupportedProtocols) {
        Scope legacy(protocol);
        require(Scope::translatesUwp(&request), "UWP mapping missing in the 1.21 reader");
        bool leaked = false;
        std::jthread other([&] { leaked = Scope::translatesUwp(&request); });
        other.join();
        require(!leaked, "concurrent reads must be independent");
        try {
            Scope nested(2225);
            require(!Scope::translatesUwp(&request), "nested native read must mask the legacy scope");
            throw protocol;
        } catch (int) {}
        require(Scope::translatesUwp(&request), "exception must restore the enclosing reader");
    }
    for (int protocol : kP120Protocols) {
        Scope legacy(protocol);
        require(Scope::translatesUwp(&request), "UWP login mapping missing in the 1.20 reader");
        bool leaked = false;
        std::jthread other([&] { leaked = Scope::translatesUwp(&request); });
        other.join();
        require(!leaked, "1.20 login platform scope must stay thread local");
        Scope handler(protocol, &request);
        require(Scope::translatesUwp(&request) && !Scope::translatesUwp(&otherRequest),
                "1.20 handler projection must match its request");
        Scope missing(protocol, nullptr);
        require(!Scope::translatesUwp(&request), "missing 1.20 requests must not enable a projection");
    }
    require(!Scope::translatesUwp(&request), "no mapping between decode and dispatch");
    for (int protocol : packet_adapters::kP121SupportedProtocols) {
        Scope handler(protocol, &request);
        require(Scope::translatesUwp(&request) && !Scope::translatesUwp(&otherRequest),
                "second validation must match the bound request only");
        {
            Scope nested(2225, &request);
            require(!Scope::translatesUwp(&request), "no projection on the native route");
        }
        require(Scope::translatesUwp(&request), "restore the enclosing handler");
        Scope missing(protocol, nullptr);
        require(!Scope::translatesUwp(&request), "missing requests must never enable a projection");
    }
    require(!Scope::translatesUwp(&request), "no mapping after the native handler returns");
}

void testPartialResidentInstall() {
    using Hook = native::NetworkHook;
    native::ResidentHooks hooks;
    unsigned requestCalls = 0;
    unsigned broadcastCalls = 0;
    auto installRequest = [&] { ++requestCalls; return 0; };
    auto installBroadcast = [&] { return ++broadcastCalls == 1 ? -1 : 0; };

    require(!hooks.mayHavePublished(), "an unopened hook ledger should permit unload");
    require(hooks.ensure(Hook::RequestSettings, installRequest) == 0 && hooks.installed(Hook::RequestSettings),
            "successful patch must be recorded");
    require(hooks.ensure(Hook::Broadcast, installBroadcast) == -1 && !hooks.installed(Hook::Broadcast) &&
                hooks.mayHavePublished(), "partial installation must retain the previously published detour");
    require(hooks.ensure(Hook::RequestSettings, installRequest) == 0 && requestCalls == 1 &&
                hooks.ensure(Hook::Broadcast, installBroadcast) == 0 && broadcastCalls == 2,
            "retry should leave resident trampolines alone and install only missing hooks");
}

void testExclusiveControlOperations() {
    struct HostFailure {};
    std::atomic_flag busy{};
    try {
        native::HookControlOperation first(busy);
        require(static_cast<bool>(first), "first lifecycle operation should enter");
        {
            native::HookControlOperation reentrant(busy);
            require(!reentrant, "lifecycle reentry must refuse without waiting");
        }
        bool enteredOnAnotherThread = false;
        std::jthread competing([&] {
            native::HookControlOperation other(busy);
            enteredOnAnotherThread = static_cast<bool>(other);
        });
        competing.join();
        require(!enteredOnAnotherThread, "concurrent lifecycle operation must refuse until cleanup completes");
        throw HostFailure{};
    } catch (HostFailure const&) {
        // Simulates a host call unwinding the lifecycle operation.
    }
    native::HookControlOperation afterFailure(busy);
    require(static_cast<bool>(afterFailure), "failure must release the lifecycle operation");
}

} // namespace

void runHookLifecycleTests() {
    testDisconnectDiagnostics();
    testLoginFrameOwnership();
    testLoginPlatformScope();
    testCloseRacingAnEnteredListener();
    testRetiredListenerSnapshot();
    testStopDuringSetup();
    testPartialResidentInstall();
    testExclusiveControlOperations();
}

} // namespace magicstar::tests
