#include "MagicStar/Native/HookControlOperation.h"
#include "MagicStar/Runtime/CallbackGate.h"

#include <atomic>
#include <latch>
#include <memory>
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
    auto oldGate = std::make_shared<CallbackGate>();
    auto staleListener = [oldGate] { return static_cast<bool>(oldGate->tryEnter()); };
    require(staleListener(), "registered listener should run");
    require(oldGate->tryCloseWhenIdle(), "idle listener registration should close");
    oldGate.reset();
    CallbackGate newGate;
    require(static_cast<bool>(newGate.tryEnter()), "the new registration admits listeners");
    require(!staleListener(), "an older dispatch snapshot must stay closed after re-enable");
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
    testExclusiveControlOperations();
}

} // namespace magicstar::tests
