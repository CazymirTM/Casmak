#include "ol/particles.hpp"

#include "ol/entity.hpp"
#include "ol/game.hpp"
#include "ol/script_items.hpp"

namespace ol {

const char *const particleColors[] = {"Natural", "Red", "Green", "Blue", "Purple", "Gold", "Rainbow", nullptr};

namespace {

constexpr int32_t noBone = -1;

/* The colors between "Natural" and "Rainbow". */
constexpr float shades[][3] = {
    {1.0F, 0.1F, 0.1F}, {0.1F, 1.0F, 0.2F}, {0.2F, 0.4F, 1.0F}, {0.7F, 0.2F, 1.0F}, {1.0F, 0.75F, 0.1F},
};
constexpr int32_t rainbow = count(shades) + 1;

/* These natives answer with more than a bool, which is in the lowest bit. */
bool ask(NativeId native, uint32_t number) {
    return (native.call<uint64_t>(number) & 1U) != 0;
}

/* Whether the game gave this number to an effect. Its numbers have no sign, so a large one is less than 0 here. */
constexpr bool isEffect(int32_t number) {
    constexpr int32_t failed = -1;
    return number != 0 && number != failed;
}

bool isThere(int32_t number) {
    return ask(natives::particleExists, static_cast<uint32_t>(number));
}

int32_t start(NativeId native, const Particle &particle, const Entity &entity, int32_t bone,
              const ParticlePlacing &placing, float scale) {
    natives::particlesUse.call(particle.file);
    return native.call<int32_t>(particle.effect, entity, bone, placing.offset, placing.rotation, scale, 0, 0, 0, 0, 0);
}

int32_t startAt(NativeId native, const Particle &particle, const Vec3 &position, const Vec3 &rotation, float scale) {
    natives::particlesUse.call(particle.file);
    return native.call<int32_t>(particle.effect, position, rotation, scale, 0, 0, 0, 0, 0);
}

/* Goes from 1 to 0 and back in two of the three parts of the rainbow. */
float rainbowShade(uint32_t part) {
    constexpr uint32_t partFrames = 60;
    const uint32_t frame = (frameNumber() + (part * partFrames)) % (3 * partFrames);
    const float way = static_cast<float>(frame) / static_cast<float>(partFrames);
    if (way >= 2.0F) {
        return 0.0F;
    }
    return way > 1.0F ? 2.0F - way : way;
}

void paint(int32_t number, int32_t color) {
    if (!isEffect(number) || color <= 0) {
        return;
    }
    if (color >= rainbow) {
        natives::particleColor.call(number, rainbowShade(0), rainbowShade(1), rainbowShade(2), false);
        return;
    }
    const auto &[red, green, blue] = shades[color - 1];
    natives::particleColor.call(number, red, green, blue, false);
}

} // namespace

bool loadParticles(uint32_t file) {
    if (ask(natives::particlesLoaded, file)) {
        return true;
    }
    natives::particlesLoad.call(file);
    return false;
}

int32_t boneOf(const Entity &entity, uint32_t name) {
    return natives::entityBone.isKnown() ? natives::entityBone.call<int32_t>(entity, name) : noBone;
}

void burstParticle(const Particle &particle, const Entity &entity, uint32_t bone, float scale) {
    start(natives::particleStart, particle, entity, bone == 0 ? noBone : boneOf(entity, bone), {}, scale);
}

void burstParticleAt(const Particle &particle, const Vec3 &position, float scale, const Vec3 &rotation) {
    startAt(natives::particleStartAt, particle, position, rotation, scale);
}

int32_t placeParticle(const Particle &particle, const Vec3 &position, float scale, int32_t color) {
    const int32_t number = startAt(natives::particlePlace, particle, position, {}, scale);
    paint(number, color);
    return number;
}

void stopParticle(int32_t number) {
    if (!isEffect(number)) {
        return;
    }
    /* This only reaches an effect of the script that runs now. But it also tells any effect how to end: at once, or
     * where that native is not known, with the fire that is left fading away. */
    const NativeId native = natives::particleRemove.isKnown() ? natives::particleRemove : natives::particleStop;
    native.call(number);
    removeScriptItem(ScriptItem::Effect, static_cast<uint32_t>(number));
}

void ParticleLoop::stop() {
    for (int32_t &number : numbers_) {
        stopParticle(number);
        number = 0;
    }
    entity_ = {};
}

void ParticleLoop::start() {
    bool any = false;
    for (int32_t i = 0; i < bones_.size() && i < mostBones; i++) {
        const int32_t bone = boneOf(entity_, bones_[i]);
        if (bone != noBone) {
            numbers_[i] = ol::start(natives::particleLoop, shown_, entity_, bone, {}, scale_);
            any = true;
        }
    }
    if (!any) {
        numbers_[0] = ol::start(natives::particleLoop, shown_, entity_, noBone, otherwise_, scale_);
    }
    seen_ = frameNumber();
}

bool ParticleLoop::isRunning() const {
    // NOLINTNEXTLINE(readability-use-anyofallof): there is no standard library here
    for (const int32_t number : numbers_) {
        if (isEffect(number) && isThere(number)) {
            return true;
        }
    }
    return false;
}

/* The game ends an effect together with its script. One answer is not enough, or there would soon be two of them. */
bool ParticleLoop::isLost() {
    constexpr uint32_t checkFrames = 30;
    constexpr uint32_t lostFrames = 60;
    const uint32_t unseen = frameNumber() - seen_;
    if (unseen < checkFrames) {
        return false;
    }
    if (isRunning()) {
        seen_ = frameNumber();
        return false;
    }
    return unseen >= lostFrames;
}

void ParticleLoop::update(const Particle *particle, const Entity &entity, float scale, int32_t color) {
    constexpr uint32_t paintFrames = 6;
    const bool wanted = particle && entity;
    const bool same =
        wanted && particle->effect == shown_.effect && entity == entity_ && scale == scale_ && color == color_;
    /* The entity may be gone already, but not its effects. */
    if (entity_.handle() && (!same || isLost())) {
        stop();
    }
    if (wanted && !entity_.handle() && loadParticles(particle->file)) {
        shown_ = *particle;
        entity_ = entity;
        scale_ = scale;
        color_ = color;
        start();
    }
    if (entity_.handle() && frameNumber() % paintFrames == 0) {
        for (const int32_t number : numbers_) {
            paint(number, color);
        }
    }
}

} // namespace ol
