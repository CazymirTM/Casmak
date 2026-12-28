#include "common/map_mark.hpp"

#include "common/game_marks.hpp"

using namespace ol;

namespace {

constexpr uint32_t dotStyle = 0xac3a2a2b; /* the game itself has no marks like this */

void removeMark(uint32_t number) {
    removeScriptItem(ScriptItem::MapMark, number);
}

} // namespace

void MapMark::show(const Vec3 &place) {
    if (mark_ == 0 || !menu::natives::mapMarkMove.call<bool>(mark_, place)) {
        mark_ = menu::natives::mapMarkAdd.call<uint32_t>(dotStyle, place);
    }
}

void MapMark::hide() {
    if (mark_ != 0) {
        removeMark(mark_);
        mark_ = 0;
    }
}

int32_t removeAllMapMarks() {
    int32_t removed = 0;
    for (const GameMark &mark : GameMarks()) {
        if (mark.style == dotStyle) {
            removeMark(mark.number);
            removed++;
        }
    }
    return removed;
}
