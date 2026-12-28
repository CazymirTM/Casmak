#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "ol_loader/game.hpp"

namespace ol::loader {

/* A place where the game's own thread runs a routine in every frame, and can be led to the menu instead. */
struct FrameSource {
    enum class Kind : uint8_t {
        Call, /* in the code of a native that scripts use all the time */
        Slot, /* in the data: the routine that runs a script */
    };

    Kind kind = Kind::Call;
    uint64_t address = 0;
    uint64_t routine = 0; /* what it leads to now */

    /* What has to be at the address to lead to `target`. */
    [[nodiscard]] std::vector<uint8_t> leadingTo(uint64_t target) const;
};

/* The slot of the scripts, or nothing when it holds something unknown. */
std::optional<FrameSource> findScriptSource(const Game &game);

/* The calls in the code. When another tool or a patch of the game has changed one of them, the slot of the scripts
 * takes their place. Empty when that is not as expected either. Not for a game that hides its code. */
std::vector<FrameSource> findFrameSources(const Game &game);

} // namespace ol::loader
