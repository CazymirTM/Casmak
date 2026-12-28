#include "check.hpp"
#include "fake_natives.hpp"
#include "recorded.hpp"

#include "ol/ol.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

using namespace ol;

namespace {

using Freeze = test::Recorded<natives::entityFreeze>;
using Move = test::Recorded<natives::entityMove>;
using RayStart = test::Recorded<natives::rayStart>;
using Velocity = test::Recorded<natives::entityVelocity>;

constexpr const char *noClip = "No clip (L1/R1 down/up, L3 fast)";
constexpr Vec3 cameraForward = {.y = 1.0F};

bool isJumping;
bool isBlocked;

Vec3 movedTo() {
    return Move::argument<Vec3>(2);
}

void openMovement() {
    test::start();
    Freeze::use();
    Move::use();
    RayStart::use();
    Velocity::use();
    test::put(menu::natives::pedJumping, +[](NativeContext *context) { context->result[0].u = isJumping ? 1 : 0; });
    test::put(natives::frameTime, +[](NativeContext *context) { context->result[0].f = 0.05F; });
    test::put(
        natives::rayResult, +[](NativeContext *context) {
            const int32_t hit = isBlocked ? 1 : 0;
            std::memcpy(context->args[1].p, &hit, sizeof hit);
            context->result[0].u = 2;
        });
    test::put(addresses::cameraForward, &cameraForward);
    isJumping = false;
    isBlocked = false;
    test::openMenu();
    CHECK(test::choose("Self Menu"));
    CHECK(test::choose("Movement"));
}

} // namespace

TEST(noClipHoldsAndLetsGo) {
    openMovement();
    CHECK(test::choose(noClip));
    CHECK_EQUAL(Freeze::args[2].u, 1);
    const float height = movedTo().z;
    test::frame(buttons::r1);
    CHECK_EQUAL(movedTo().z, height + 0.4F);
    test::frame(buttons::r1 | buttons::l3);
    CHECK_EQUAL(movedTo().z, height + 1.6F);

    CHECK(test::choose(noClip));
    CHECK_EQUAL(Freeze::args[2].u, 0);
    const int32_t count = Move::count;
    test::frame(buttons::r1);
    CHECK_EQUAL(Move::count, count);
}

TEST(noClipGoesAlongWithATeleport) {
    static Vec3 place;
    openMovement();
    place = fake::playerPosition;
    test::put(
        natives::entityPosition, +[](NativeContext *context) { std::memcpy(context->result, &place, sizeof place); });
    CHECK(test::choose(noClip));
    place.x += 500.0F;
    test::frame();
    CHECK_EQUAL(movedTo().x, place.x);
    CHECK(test::choose(noClip));
}

TEST(goesThroughAWallAndIsSolidAgainBehindIt) {
    using Collision = test::Recorded<menu::natives::entityCollision>;
    static float ground;
    static bool isGroundThere;
    openMovement();
    Collision::use();
    ground = fake::playerPosition.z - 1.0F;
    isGroundThere = true;
    test::put(
        natives::surfaceHeight, +[](NativeContext *context) {
            std::memcpy(context->args[3].p, &ground, sizeof ground);
            context->result[0].u = isGroundThere ? 1 : 0;
        });
    const auto pushStick = [](int8_t way = -128) {
        ol_core_pad(0, 0, way, 0, 0);
        test::game.frameIndex++;
        ol_core_tick();
    };
    CHECK(test::choose("Walk through walls"));
    pushStick();
    CHECK_EQUAL(Move::count, 0);

    isBlocked = true;
    pushStick();
    CHECK_EQUAL(Collision::args[2].u, 0);
    CHECK_EQUAL(Move::count, 1);
    CHECK(movedTo().y > fake::playerPosition.y);
    CHECK_EQUAL(movedTo().z, fake::playerPosition.z);

    /* In an empty building. */
    isBlocked = false;
    isGroundThere = false;
    for (int32_t i = 0; i < 20; i++) {
        pushStick(0);
    }
    CHECK_EQUAL(Collision::args[2].u, 0);
    CHECK_EQUAL(movedTo().z, fake::playerPosition.z);

    isGroundThere = true;
    pushStick();
    CHECK_EQUAL(Collision::args[2].u, 1);

    /* Without a wall in the way. */
    isGroundThere = false;
    pushStick();
    CHECK_EQUAL(Collision::args[2].u, 0);
    isGroundThere = true;
    pushStick(0);
    CHECK_EQUAL(Collision::count, 4);
    CHECK_EQUAL(Collision::args[2].u, 1);
    CHECK(test::choose("Walk through walls"));
}

/* --- Multi jump ------------------------------------------------------------------------------ */

namespace {

/* A player who jumps, runs, rises and falls as in the game. It decides the speed of somebody on their feet by itself,
 * whatever it is told. Being frozen does not keep them from falling: only a teleport takes their speed away, and
 * nothing may teleport them, which would start their body and animation anew. */
class Jumper {
  public:
    static constexpr float middle = 1.0F; /* of somebody who stands, above their feet */
    static constexpr float seconds = 1.0F / 30.0F;

    static void use() {
        place = {.x = 5.0F, .z = middle};
        speed = {};
        stick = 0;
        slope = 0.0F;
        mapGround = 0.0F;
        landingFrames = 0;
        teleports = 0;
        isFrozen = false;
        isStill = false;
        isObstacleThere = false;
        test::putRest(needs<menu::natives::pedCanRagdoll, natives::entityInvincible>);
        test::putRest(needs<menu::natives::pedSwimming, menu::natives::pedIsDown, Entity::velocityNeeds>);
        test::put(
            natives::frameTime, +[](NativeContext *context) { context->result[0].f = isStill ? 0.0001F : seconds; });
        test::put(natives::entityHealth, +[](NativeContext *context) { context->result[0].i = 200; });
        test::put(natives::entityHeight, +[](NativeContext *context) { context->result[0].f = place.z - mapGround; });
        test::put(
            natives::entityPosition,
            +[](NativeContext *context) { std::memcpy(context->result, &place, sizeof place); });
        test::put(
            natives::entityVelocity,
            +[](NativeContext *context) { std::memcpy(context->result, &speed, sizeof speed); });
        test::put(
            natives::entitySetVelocity, +[](NativeContext *context) {
                if (place.z > middle) {
                    std::memcpy(&speed, &context->args[2], sizeof speed);
                }
            });
        test::put(
            natives::entityMove, +[](NativeContext *context) {
                std::memcpy(&place, &context->args[2], sizeof place);
                speed = {};
                teleports++;
            });
        test::put(natives::entityFreeze, +[](NativeContext *context) { isFrozen = context->args[2].u != 0; });
        test::put(addresses::inventoryLock, &scriptLock);
        test::putRest(needs<addresses::lockEnter, addresses::lockLeave>);
        test::put(addresses::entitySlide, slide);
        test::put(
            natives::surfaceHeight, +[](NativeContext *context) {
                Vec3 from;
                std::memcpy(&from, &context->args[0], sizeof from);
                const float ground = mapGround + (from.y * slope);
                std::memcpy(context->args[3].p, &ground, sizeof ground);
                context->result[0].u = 1;
            });
        test::put(
            natives::rayStart, +[](NativeContext *context) {
                Vec3 from;
                Vec3 to;
                std::memcpy(&from, &context->args[0], sizeof from);
                std::memcpy(&to, &context->args[2], sizeof to);
                const bool isDownwards = to.z < from.z - 0.5F;
                isFloorHit = isDownwards ? to.z <= 0.0F : isObstacleThere;
            });
        test::put(
            natives::rayResult, +[](NativeContext *context) {
                const int32_t hit = isFloorHit ? 1 : 0;
                std::memcpy(context->args[1].p, &hit, sizeof hit);
                context->result[0].u = 2;
            });
    }

    /* One frame. The game starts its own jump in the frame of the button, when it can. */
    static void step(bool isPressed = false, uint32_t held = 0) {
        constexpr float jumpSpeed = 4.0F;
        const bool isOnFloor = place.z <= middle;
        if (isPressed && isOnFloor && !isJumping) {
            speed.z = jumpSpeed;
            isJumping = true;
        }
        const Vec3 start = place;
        place += speed * seconds;
        isJumping = isJumping && !isFrozen;
        if (place.z > middle) {
            speed.z -= gravity * seconds;
            landingFrames = 5;
        } else {
            place.z = middle;
            speed.z = speed.z > 0.0F ? speed.z : 0.0F;
            isJumping = isJumping && landingFrames-- > 0; /* the end of its animation */
        }
        ol_core_pad(held | (isPressed ? buttons::cross : 0), 0, stick, 0, 0);
        test::game.frameIndex++;
        ol_core_tick();
        pace = (place - start) * (1.0F / seconds);
    }

    using Place = float __attribute__((vector_size(16)));

    static void slide(uintptr_t /*object*/, Place to, int32_t /*updatesWorld*/, int32_t updatesBody,
                      int32_t isTeleport) {
        CHECK_EQUAL(updatesBody, 1);
        CHECK_EQUAL(isTeleport, 0);
        place = {.x = to[0], .y = to[1], .z = to[2]};
    }

    [[nodiscard]] static bool isInAir() { return place.z > middle; }

    static float highestJump() {
        float highest = 0.0F;
        step(true);
        step();
        step();
        while (isInAir()) {
            highest = place.z > highest ? place.z : highest;
            step();
        }
        for (int32_t i = 0; i < 20; i++) {
            step();
        }
        return highest;
    }

    static inline int32_t teleports;
    static inline bool isFrozen;
    static inline Vec3 pace; /* how fast they really went in the last frame */
    static inline uint64_t scriptLock;
    static inline int8_t stick; /* the left one; -128 is forwards */
    static inline float slope;  /* metres up for each metre forwards */
    static inline bool isStill; /* the world, such as while the menu is open */
    static inline bool isObstacleThere;
    static inline Vec3 place;
    static inline Vec3 speed;
    static inline float mapGround; /* lower than 0 when the player stands on something else, such as a car */
    static inline int32_t landingFrames;
    static inline bool isFloorHit;
};

/* Chooses a row, and leaves the menu so that the buttons are for the player. The menu opens where it was. */
void chooseAndLeave(const char *row) {
    Jumper::isStill = true;
    test::openMenu();
    CHECK(test::choose(row));
    test::press(test::openCombo);
    Jumper::isStill = false;
}

void startJumper() {
    openMovement();
    test::press(test::openCombo);
    Jumper::use();
}

} // namespace

TEST(noClipWaitsForTheFreeCamera) {
    openMovement();
    test::putRest(needs<menu::natives::cameraCreate, menu::natives::cameraDestroy, menu::natives::cameraRender,
                        menu::natives::cameraActivate, menu::natives::cameraSetPosition,
                        menu::natives::cameraSetRotation, natives::sceneFocus, natives::cameraPosition,
                        natives::entitySpin, Entity::velocityNeeds, Player::teleportNeeds>);
    CHECK(test::choose(noClip));
    for (int32_t i = 0; i < 2; i++) {
        test::press(buttons::circle);
    }
    CHECK(test::choose("Misc Menu"));
    CHECK(test::choose("View & Camera"));
    CHECK(test::choose("Camera"));
    CHECK(test::choose("Free cam (Square: land there)"));
    const int32_t moves = Move::count;
    test::frames(5);
    test::frame(buttons::r1);
    CHECK_EQUAL(Move::count, moves);
    CHECK(test::choose("Free cam (Square: land there)"));
    test::frames(20);
    CHECK(Move::count > moves);
    for (int32_t i = 0; i < 3; i++) {
        test::press(buttons::circle);
    }
    CHECK(test::choose("Self Menu"));
    CHECK(test::choose("Movement"));
    CHECK(test::choose(noClip));
}

TEST(theFreeCameraHasTheWholeController) {
    constexpr const char *freeCam = "Free cam (Square: land there)";
    constexpr uint32_t mostButtons = buttons::l2 | buttons::r2 | buttons::l3 | buttons::r1;
    openMovement();
    test::putRest(needs<menu::natives::cameraCreate, menu::natives::cameraDestroy, menu::natives::cameraRender,
                        menu::natives::cameraActivate, menu::natives::cameraSetPosition,
                        menu::natives::cameraSetRotation, natives::sceneFocus, natives::cameraPosition,
                        natives::entitySpin, Entity::velocityNeeds, Player::teleportNeeds>);
    for (int32_t i = 0; i < 2; i++) {
        test::press(buttons::circle);
    }
    CHECK(test::choose("Misc Menu"));
    CHECK(test::choose("View & Camera"));
    CHECK(test::choose("Camera"));
    CHECK(test::choose(freeCam));
    CHECK_EQUAL(Freeze::args[2].u, 1);

    test::game.leftStick = {.x = 100, .y = -120};
    test::frames(2);
    CHECK_EQUAL(test::game.seenLeftStick.x, 0); /* the player does not walk */
    CHECK_EQUAL(test::game.seenLeftStick.y, 0);
    CHECK_EQUAL(padInput().leftStick.y, -120); /* and the camera flies */
    CHECK_EQUAL(test::frame(mostButtons | buttons::options) & (mostButtons | buttons::options), mostButtons);
    test::frame();

    CHECK(test::choose(freeCam));
    CHECK_EQUAL(Freeze::args[2].u, 0);
    test::frames(2);
    CHECK_EQUAL(test::game.seenLeftStick.x, 100);
    CHECK_EQUAL(test::game.seenLeftStick.y, -120);
    CHECK_EQUAL(test::frame(buttons::l2) & buttons::l2, 0);
}

/* --- The speed of the player ----------------------------------------------------------------- */

namespace {

constexpr const char *superJump = "Super jump";
constexpr const char *superRun = "Super run";
constexpr float jogging = 5.0F; /* metres per second */

/* Returns the greatest change of their real speed over the ground in one frame. */
float runFor(float seconds) {
    float greatest = 0.0F;
    for (float passed = 0.0F; passed < seconds; passed += Jumper::seconds) {
        const float before = Jumper::pace.y;
        Jumper::step();
        greatest = std::max(greatest, std::fabs(Jumper::pace.y - before));
    }
    return greatest;
}

} // namespace

TEST(superJumpStopsAtACeiling) {
    startJumper();
    chooseAndLeave(superJump);
    Jumper::isObstacleThere = true;
    Jumper::step(true);
    Jumper::step();
    CHECK(Jumper::speed.z <= 4.0F);
    Jumper::isObstacleThere = false;
    Jumper::step();
    CHECK(Jumper::speed.z <= 4.0F);
    chooseAndLeave(superJump);
}

TEST(superRunSpeedsUpSmoothly) {
    startJumper();
    chooseAndLeave(superRun);
    Jumper::speed.y = jogging;
    Jumper::step();
    CHECK(runFor(2.0F) < 0.6F);
    CHECK(std::fabs(Jumper::pace.y - (2.0F * jogging)) < 0.1F); /* x2 */
    CHECK(runFor(3.0F) < 0.01F);                                /* and it stays there */
    CHECK_EQUAL(Jumper::speed.y, jogging);                      /* the animation goes on as it was */
    CHECK_EQUAL(Jumper::teleports, 0);

    Jumper::speed.y = 2.0F; /* they walk again */
    Jumper::step();
    CHECK(runFor(1.0F) < 1.5F);
    CHECK(std::fabs(Jumper::pace.y - 2.0F) < 0.01F);
    Jumper::speed.y = 0.0F;
    runFor(0.1F);
    CHECK_EQUAL(Jumper::pace.y, 0.0F);
    chooseAndLeave(superRun);
}

TEST(superRunLeavesWalkingAndFallingAlone) {
    startJumper();
    chooseAndLeave(superRun);
    Jumper::speed.y = 1.5F;
    runFor(1.0F);
    CHECK(std::fabs(Jumper::pace.y - 1.5F) < 0.01F);
    Jumper::place.z = 50.0F;
    Jumper::speed = {.y = jogging};
    runFor(0.5F);
    CHECK(Jumper::pace.y > jogging);
    CHECK(std::fabs(Jumper::pace.z - Jumper::speed.z) < 0.5F); /* no faster down */
    chooseAndLeave(superRun);
}

TEST(superRunLetsThePlayerJump) {
    startJumper();
    const float normal = Jumper::highestJump();
    chooseAndLeave(superRun);
    Jumper::speed.y = jogging;
    runFor(2.0F);
    CHECK(std::fabs(Jumper::highestJump() - normal) < 0.01F);
    Jumper::step(true);
    Jumper::step();
    CHECK(Jumper::pace.y > 9.0F);
    chooseAndLeave(superRun);
}

TEST(superRunFollowsAHill) {
    startJumper();
    chooseAndLeave(superRun);
    Jumper::speed.y = jogging;
    runFor(2.0F);
    Jumper::slope = 0.2F;
    Jumper::place = {.z = Jumper::middle};
    test::frame();
    CHECK(std::fabs(Jumper::place.z - Jumper::middle - (jogging * Jumper::seconds * 0.2F)) < 0.01F);
    chooseAndLeave(superRun);
}

TEST(superRunStopsAtAWall) {
    startJumper();
    chooseAndLeave(superRun);
    Jumper::speed.y = jogging;
    runFor(2.0F);
    Jumper::isObstacleThere = true;
    Jumper::step();
    CHECK(std::fabs(Jumper::pace.y - jogging) < 0.01F); /* only what the game does */
    chooseAndLeave(superRun);
}
