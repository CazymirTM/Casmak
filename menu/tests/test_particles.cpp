#include "check.hpp"
#include "fake_natives.hpp"
#include "recorded.hpp"

#include "ol/ol.hpp"

#include <set>

/* Effects that go on, in a game whose natives only end those of the script that asks. */

using namespace ol;

namespace {

/* The effects that the game shows, all of one script. */
struct Effects {
    static inline std::set<uint32_t> shown;
    static inline std::set<uint32_t> atOnce; /* those that do not fade when they end */
    static inline size_t faded;
    static inline uint32_t last;
    static inline bool isOwnScript; /* whether the menu runs in the script that started them */

    static void end(uint32_t number) {
        if (shown.erase(number) != 0 && !atOnce.contains(number)) {
            faded++;
        }
    }

    static void use() {
        shown.clear();
        atOnce.clear();
        faded = 0;
        last = 256;
        isOwnScript = true;
        test::put(natives::particlesLoaded, +[](NativeContext *context) { context->result[0].u = 1; });
        test::put(natives::entityBone, +[](NativeContext *context) { context->result[0].i = 4; });
        test::put(
            natives::particleLoop, +[](NativeContext *context) {
                shown.insert(++last);
                context->result[0].i = static_cast<int32_t>(last);
            });
        test::put(
            natives::particleExists, +[](NativeContext *context) {
                context->result[0].u = shown.contains(static_cast<uint32_t>(context->args[0].u)) ? 1 : 0;
            });
        test::put(
            natives::particleStop, +[](NativeContext *context) {
                const auto number = static_cast<uint32_t>(context->args[0].u);
                atOnce.erase(number);
                if (isOwnScript) {
                    end(number);
                }
            });
        test::put(
            natives::particleRemove, +[](NativeContext *context) {
                const auto number = static_cast<uint32_t>(context->args[0].u);
                atOnce.insert(number);
                if (isOwnScript) {
                    end(number);
                }
            });
        test::put(
            addresses::scriptItemRemove, +[](ScriptItem kind, uint32_t number) {
                CHECK(kind == ScriptItem::Effect);
                end(number);
            });
        test::putRest(needs<particleNeeds, natives::particleColor>);
    }
};

constexpr size_t flames = 3; /* the head and both hands */

void openAbilities() {
    test::start();
    Effects::use();
    test::openMenu();
    CHECK(test::choose("Self Menu"));
    CHECK(test::choose("Abilities"));
}

} // namespace

TEST(ghostRiderLeavesNoFire) {
    openAbilities();
    for (int32_t i = 0; i < 5; i++) {
        CHECK(test::choose("Ghost rider"));
        test::frames(100);
        CHECK_EQUAL(Effects::shown.size(), flames);
        CHECK(test::choose("Ghost rider"));
        CHECK_EQUAL(Effects::shown.size(), 0U);
    }
}

TEST(ghostRiderEndsAtOnceInAnyScript) {
    openAbilities();
    CHECK(test::choose("Ghost rider"));
    CHECK_EQUAL(Effects::shown.size(), flames);
    Effects::isOwnScript = false;
    CHECK(test::choose("Ghost rider"));
    CHECK_EQUAL(Effects::shown.size(), 0U);
    CHECK_EQUAL(Effects::faded, 0U);
}

TEST(ghostRiderFadesWhereTheGameCannotEndItAtOnce) {
    openAbilities();
    test::remove(natives::particleRemove);
    CHECK(test::choose("Ghost rider"));
    Effects::isOwnScript = false;
    CHECK(test::choose("Ghost rider"));
    CHECK_EQUAL(Effects::shown.size(), 0U);
    CHECK_EQUAL(Effects::faded, flames);
}

TEST(ghostRiderNeverHasTwoFires) {
    openAbilities();
    Effects::isOwnScript = false;
    for (int32_t i = 0; i < 6; i++) {
        CHECK(test::choose("Ghost rider"));
        CHECK_EQUAL(Effects::shown.size(), i % 2 == 0 ? flames : 0U);
    }
}

TEST(ghostRiderComesBackAfterTheGameEndedIt) {
    openAbilities();
    CHECK(test::choose("Ghost rider"));
    Effects::shown.clear();
    test::frames(100);
    CHECK_EQUAL(Effects::shown.size(), flames);
    CHECK(test::choose("Ghost rider"));
    CHECK_EQUAL(Effects::shown.size(), 0U);
}

TEST(ghostRiderEndsWithoutAPlayer) {
    openAbilities();
    CHECK(test::choose("Ghost rider"));
    CHECK_EQUAL(Effects::shown.size(), flames);
    test::put(addresses::entityObject, +[](const Handle * /*entity*/) -> uintptr_t { return 0; });
    test::frame();
    CHECK_EQUAL(Effects::shown.size(), 0U);
    test::put(addresses::entityObject, fake::entityObject);
    test::frames(2);
    CHECK_EQUAL(Effects::shown.size(), flames);
    CHECK(test::choose("Ghost rider"));
}
