#pragma once

#include <cstdint>

#include "ol_loader/process.hpp"

namespace ol::loader {

/* Where the game finds the function that reads the controller, and what can be in there. */
struct PadHook {
    uint64_t slot = 0;
    uint64_t system = 0;     /* the console's own function, or 0 when it was not found */
    uint64_t trampoline = 0; /* what the loader put in the slot. It also calls the tool that was there before */
    uint64_t direct = 0;     /* another trampoline, which calls only the console's function */
};

/*
 * Keeps the menu on the controller. A frame generation tool that hooked the controller before the menu puts the
 * console's function back when it stops, without a look at what is in the slot by then. The menu would then go on
 * without ever seeing a button.
 */
class PadGuard {
  public:
    enum class State : uint8_t {
        InPlace,
        Removed,  /* the console's function is back, seen for the first time */
        Restored, /* and now the menu is */
        Replaced, /* another tool came later. It may call the menu itself, so a hook on top could go in circles */
        GivenUp,  /* something removes the hook again and again */
        Unknown,  /* the slot could not be read or written */
    };

    static constexpr int32_t mostRepairs = 20;

    PadGuard(const Process &process, const PadHook &hook) : process_(process), hook_(hook) {}

    State poll();

  private:
    State check(uint64_t routine);

    Process process_;
    PadHook hook_;
    State state_ = State::InPlace;
    uint64_t other_ = 0; /* the last routine of another tool, to log each once */
    int32_t repairs_ = 0;
};

} // namespace ol::loader
