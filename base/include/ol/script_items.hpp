#pragma once

#include "ol/native.hpp"

namespace ol {

/* What a script makes, and the game removes together with it. */
enum class ScriptItem : int32_t {
    Effect = 0,
    MapMark = 16,
};

/* Removes one at once, whichever script made it. The natives for this only look at the script they are called from, and
 * the menu does not always run in the same one. */
void removeScriptItem(ScriptItem kind, uint32_t number);

inline constexpr auto scriptItemNeeds =
    listOf<addresses::scriptItemRemove, addresses::inventoryLock, addresses::lockEnter, addresses::lockLeave>;

} // namespace ol
