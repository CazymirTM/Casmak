#include "ol/script_items.hpp"

namespace ol {

void removeScriptItem(ScriptItem kind, uint32_t number) {
    using Lock = void(uintptr_t lock);
    auto *const enter = addresses::lockEnter.function<Lock>();
    auto *const leave = addresses::lockLeave.function<Lock>();
    auto *const remove = addresses::scriptItemRemove.function<void(ScriptItem kind, uint32_t number)>();
    if (enter && leave && remove) {
        const uintptr_t lock = addresses::inventoryLock.get();
        enter(lock);
        remove(kind, number);
        leave(lock);
    }
}

} // namespace ol
