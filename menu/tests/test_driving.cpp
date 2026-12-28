#include "check.hpp"
#include "fake_entities.hpp"
#include "fake_natives.hpp"
#include "recorded.hpp"
#include "vehicle/crowd.hpp"

#include "ol/ol.hpp"

#include <cstring>

/* What stays from one drive to the next. */

using namespace ol;

namespace {

using Cars = test::FakeEntities<1>;
using SetVelocity = test::Recorded<natives::entitySetVelocity>;
using Explosion = test::Recorded<natives::pedExplosion>;

Vec3 place;
Vec3 speed;
bool isDriving;

void drive(const char *settings = nullptr) {
    test::start(settings);
    Cars::use(EntityKind::Vehicle);
    SetVelocity::use();
    Explosion::use();
    place = {.z = 10.0F};
    speed = {};
    isDriving = true;
    test::put(
        natives::pedVehicle, +[](NativeContext *context) {
            const Handle car = isDriving ? Cars::handle(0) : Handle();
            std::memcpy(context->result, &car, sizeof car);
        });
    test::put(
        natives::entityPosition, +[](NativeContext *context) { std::memcpy(context->result, &place, sizeof place); });
    test::put(
        natives::entityVelocity, +[](NativeContext *context) { std::memcpy(context->result, &speed, sizeof speed); });
    test::putRest(needs<natives::entitySpin>);
}

/* Metres per second. Up when the car is lower than it should be. */
float climb() {
    return SetVelocity::argument<Vec3>(2).z;
}

} // namespace

TEST(drivesInTheAirFromWhereItStartsAgain) {
    constexpr float climbToLift = 6.0F; /* for 3 metres */
    drive();
    test::openMenu();
    CHECK(test::choose("Vehicle Menu"));
    CHECK(test::choose("Driving"));
    CHECK(test::choose("Drive in air"));
    CHECK_EQUAL(climb(), climbToLift);
    place.z = 13.0F;
    test::frame();
    CHECK_EQUAL(climb(), 0.0F);
    CHECK(test::choose("Drive in air"));
    place.z = 100.0F;
    CHECK(test::choose("Drive in air"));
    CHECK_EQUAL(climb(), climbToLift);
    CHECK(test::choose("Drive in air"));
}

TEST(explodesOnlyInACrash) {
    constexpr Vec3 fast = {.y = 30.0F};
    drive();
    crowd::collisionBomb = true;
    speed = fast;
    test::frames(40);
    CHECK_EQUAL(Explosion::count, 0);
    isDriving = false; /* the player gets out, and later in again when the car stands */
    test::frames(5);
    speed = {};
    isDriving = true;
    test::frames(5);
    CHECK_EQUAL(Explosion::count, 0);
    speed = fast;
    test::frames(5);
    speed = {};
    test::frames(5);
    CHECK_EQUAL(Explosion::count, 1);
    crowd::collisionBomb = false;
}
