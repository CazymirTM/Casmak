#include "check.hpp"
#include "fake_process.hpp"

#include "ol_loader/inject.hpp"

#include <algorithm>
#include <array>
#include <memory>

#include <sys/mman.h>

using namespace ol;
using namespace ol::loader;

namespace {

/* A game of one of the supported versions that hides its code. Reading that ends the test. */
class HiddenGame {
  public:
    static constexpr uint64_t systemRoutine = 0x900001230;

    explicit HiddenGame(const Build &build)
        : image_(mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0)) {
        constexpr int runnable = 4;
        const auto base = reinterpret_cast<uint64_t>(image_);
        const uint64_t code = remote::wholePages(build.entry(addresses::codeEnd.index, base) - base);
        mprotect(image_, code, PROT_NONE);
        fakeProcess = {.memory = {{base, base + code, runnable}, {base + code, base + size, PROT_READ | PROT_WRITE}},
                       .title = build.titleIds[0],
                       .version = build.version,
                       .base = base};
        game_ = {.process = Process(1), .title = build.titleIds[0], .build = &build, .base = base};
        put(addresses::acquireSlot, game_.address(addresses::acquireRoutine));
        put(addresses::scriptSlot, game_.address(addresses::scriptRoutine));
        put(addresses::imageSlot, game_.address(addresses::imageRoutine));
        put(addresses::soundSlot, game_.address(addresses::soundRoutine));
        put(addresses::padSlot, systemRoutine);
    }
    ~HiddenGame() { munmap(image_, size); }
    HiddenGame(const HiddenGame &) = delete;
    HiddenGame &operator=(const HiddenGame &) = delete;

    [[nodiscard]] const Game &game() const { return game_; }
    [[nodiscard]] uint64_t get(AddressId slot) const { return *at(slot); }
    void put(AddressId slot, uint64_t routine) const { *at(slot) = routine; }

  private:
    static constexpr size_t size = 0xe880000;

    [[nodiscard]] uint64_t *at(AddressId slot) const { return reinterpret_cast<uint64_t *>(game_.address(slot)); }

    void *image_;
    Game game_;
};

constexpr std::array slots = {addresses::acquireSlot, addresses::imageSlot, addresses::soundSlot, addresses::padSlot,
                              addresses::scriptSlot};

using Trampolines = std::array<uint8_t, LoadedCore::trampolinesSize>;

LoadedCore coreWith(Trampolines &trampolines) {
    return {.trampolines = reinterpret_cast<uint64_t>(trampolines.data()),
            .codeHooks = 0,
            .shared = 0,
            .tick = 1,
            .pad = 2,
            .render = 4,
            .image = 5,
            .sound = 6,
            .codeSize = remote::pageSize};
}

} // namespace

TEST(knowsEachVersionWithoutItsCode) {
    for (const Build &build : builds) {
        const HiddenGame hidden(build);
        CHECK(checkGame().state == GameState::Ready);
        fakeProcess.version.clear(); /* then the size of the code has to tell */
        const GameCheck guessed = checkGame();
        CHECK(guessed.state == GameState::Ready);
        /* Some versions have the same code, and then any of them will do. */
        CHECK(guessed.game.build && std::ranges::equal(guessed.game.build->value, build.value));
    }
}

TEST(takesAnUnlistedVersionWithKnownCode) {
    for (const Build &build : builds) {
        const HiddenGame hidden(build);
        fakeProcess.version = "01.003.009";
        const GameCheck check = checkGame();
        CHECK(check.state == GameState::Ready);
        CHECK(check.game.build && std::ranges::equal(check.game.build->value, build.value));
        CHECK(check.detail.find("calls itself 01.003.009") != std::string::npos);
    }
}

TEST(refusesAnUnlistedVersionWithOtherCode) {
    const HiddenGame hidden(builds[0]);
    fakeProcess.version = "01.003.009";
    hidden.put(addresses::soundSlot, hidden.game().address(addresses::imageRoutine));
    CHECK(checkGame().state == GameState::NotReady);

    /* Values of other tools say nothing about the version. */
    hidden.put(addresses::soundSlot, HiddenGame::systemRoutine);
    hidden.put(addresses::imageSlot, HiddenGame::systemRoutine);
    CHECK(checkGame().state == GameState::Ready);
    hidden.put(addresses::acquireSlot, HiddenGame::systemRoutine);
    CHECK(checkGame().state == GameState::NotReady);

    fakeProcess.memory[0].end += remote::pageSize;
    const GameCheck check = checkGame();
    CHECK(check.state == GameState::NotReady);
    CHECK(check.game.build == nullptr);
    CHECK(check.detail.find("01.003.009 is not supported") != std::string::npos);
}

TEST(waitsUntilTheSlotsAreFilled) {
    const HiddenGame hidden(builds[0]);
    hidden.put(addresses::padSlot, hidden.game().address(addresses::padStub) + sizeof(ImportStub));
    CHECK(checkGame().state == GameState::NotReady);
    hidden.put(addresses::padSlot, HiddenGame::systemRoutine);
    CHECK(checkGame().state == GameState::Ready);
    hidden.put(addresses::imageSlot, 0);
    CHECK(checkGame().state == GameState::NotReady);
}

TEST(refusesAnotherVersion) {
    const HiddenGame hidden(builds[0]);
    hidden.put(addresses::soundSlot, hidden.game().address(addresses::imageRoutine));
    CHECK(checkGame().state == GameState::NotReady);
    hidden.put(addresses::soundSlot, HiddenGame::systemRoutine); /* of another tool */
    CHECK(checkGame().state == GameState::Ready);
    fakeProcess.memory[0].end += remote::pageSize;
    CHECK(checkGame().state == GameState::NotReady);
}

TEST(hooksTheDataAndNoCode) {
    const HiddenGame hidden(builds[0]);
    const auto trampolines = std::make_unique<Trampolines>();
    const LoadedCore core = coreWith(*trampolines);
    CHECK(installDataHooks(hidden.game(), core));
    for (const AddressId slot : slots) {
        CHECK(hidden.get(slot) >= core.trampolines && hidden.get(slot) < core.trampolines + trampolines->size());
    }
}

TEST(aHookThatFailsTakesTheOthersWithIt) {
    for (int failing = 1; failing <= static_cast<int>(slots.size()); failing++) {
        const HiddenGame hidden(builds[0]);
        std::array<uint64_t, slots.size()> before = {};
        std::ranges::transform(slots, before.begin(), [&](AddressId slot) { return hidden.get(slot); });
        const auto trampolines = std::make_unique<Trampolines>();
        fakeProcess.failingSlotWrite = failing;
        CHECK(!installDataHooks(hidden.game(), coreWith(*trampolines)));
        for (size_t i = 0; i < slots.size(); i++) {
            CHECK_EQUAL(hidden.get(slots[i]), before[i]);
        }
    }
}

TEST(theControllerComesBackWithoutAPatch) {
    const HiddenGame hidden(builds[0]);
    Process process(1);
    process.lookAtCode(); /* from here on, a patch fails */
    constexpr uint64_t trampoline = 0x2000;
    constexpr uint64_t direct = 0x3000;
    PadGuard guard(process, {.slot = hidden.game().address(addresses::padSlot),
                             .system = HiddenGame::systemRoutine,
                             .trampoline = trampoline,
                             .direct = direct});
    CHECK(guard.poll() == PadGuard::State::Removed);
    CHECK(guard.poll() == PadGuard::State::Restored);
    CHECK_EQUAL(hidden.get(addresses::padSlot), direct);
}

TEST(theHookTellsWhereTheControllerWent) {
    const HiddenGame hidden(builds[0]);
    const auto trampolines = std::make_unique<Trampolines>();
    const std::optional<PadHook> hook = installDataHooks(hidden.game(), coreWith(*trampolines));
    CHECK(hook.has_value());
    if (hook) {
        CHECK_EQUAL(hook->slot, hidden.game().address(addresses::padSlot));
        CHECK_EQUAL(hook->trampoline, hidden.get(addresses::padSlot));
        CHECK_EQUAL(hook->direct, 0); /* as the console's function is not known here */
    }
}
