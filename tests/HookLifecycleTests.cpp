#include "MagicStar/Native/HookControlOperation.h"
#include "MagicStar/Native/ResidentHooks.h"
#include "MagicStar/Runtime/CallbackGate.h"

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
    testCloseRacingAnEnteredListener();
    testRetiredListenerSnapshot();
    testStopDuringSetup();
    testPartialResidentInstall();
    testExclusiveControlOperations();
}

} // namespace magicstar::tests
