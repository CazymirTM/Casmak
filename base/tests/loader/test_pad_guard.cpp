#include "check.hpp"

#include "ol_loader/pad_guard.hpp"

using namespace ol::loader;

namespace {

using State = PadGuard::State;

constexpr uint64_t systemRead = 0x1000;
constexpr uint64_t trampoline = 0x2000;
constexpr uint64_t direct = 0x3000;
constexpr uint64_t otherTool = 0x4000;

/* The slot in the game and the guard of it. */
struct Place {
    uint64_t slot = trampoline;
    PadGuard guard;

    explicit Place(uint64_t system = systemRead, uint64_t toSystem = direct)
        : guard(Process(1), {.slot = reinterpret_cast<uint64_t>(&slot),
                             .system = system,
                             .trampoline = trampoline,
                             .direct = toSystem}) {}
};

} // namespace

TEST(leavesTheMenusOwnHookAlone) {
    Place place;
    CHECK(place.guard.poll() == State::InPlace);
    CHECK_EQUAL(place.slot, trampoline);
    place.slot = direct;
    CHECK(place.guard.poll() == State::InPlace);
    CHECK_EQUAL(place.slot, direct);
}

TEST(comesBackWhenTheSystemsFunctionIsPutBack) {
    Place place;
    place.guard.poll();
    place.slot = systemRead;
    CHECK(place.guard.poll() == State::Removed);
    CHECK_EQUAL(place.slot, systemRead); /* only at the second look */
    CHECK(place.guard.poll() == State::Restored);
    CHECK_EQUAL(place.slot, direct);
    CHECK(place.guard.poll() == State::InPlace);
}

TEST(doesNotHookOnTopOfAnotherTool) {
    Place place;
    place.slot = otherTool;
    for (int i = 0; i < 5; i++) {
        CHECK(place.guard.poll() == State::Replaced);
        CHECK_EQUAL(place.slot, otherTool);
    }
}

TEST(waitsForAToolThatHooksRightAfterwards) {
    Place place;
    place.slot = systemRead;
    CHECK(place.guard.poll() == State::Removed);
    place.slot = otherTool;
    CHECK(place.guard.poll() == State::Replaced);
    place.slot = systemRead;
    CHECK(place.guard.poll() == State::Removed);
    CHECK_EQUAL(place.slot, systemRead);
}

TEST(doesNothingWithoutTheSystemsFunction) {
    Place place(0, 0);
    place.slot = systemRead;
    CHECK(place.guard.poll() == State::Replaced);
    CHECK(place.guard.poll() == State::Replaced);
    CHECK_EQUAL(place.slot, systemRead);
}

TEST(givesUpAgainstAToolThatDoesNotStop) {
    Place place;
    for (int32_t i = 0; i < PadGuard::mostRepairs; i++) {
        place.slot = systemRead;
        place.guard.poll();
        CHECK(place.guard.poll() == State::Restored);
    }
    place.slot = systemRead;
    place.guard.poll();
    CHECK(place.guard.poll() == State::GivenUp);
    CHECK(place.guard.poll() == State::GivenUp);
    CHECK_EQUAL(place.slot, systemRead);
}
