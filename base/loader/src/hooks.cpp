#include "ol_loader/inject.hpp"

#include <array>
#include <vector>

#include "ol_loader/log.hpp"
#include "ol_loader/stub.hpp"
#include "ol_loader/verify.hpp"

namespace ol::loader {

namespace {

/* One place in the game to change. */
struct Patch {
    const char *name;
    uint64_t address;
    std::vector<uint8_t> before;
    std::vector<uint8_t> after;
};

template <typename T> std::vector<uint8_t> copyBytes(const T &value) {
    const Bytes bytes = bytesOf(value);
    return {bytes.begin(), bytes.end()};
}

/* Puts trampolines one after the other in the room for them. */
class TrampolineWriter {
  public:
    explicit TrampolineWriter(uint64_t start) : start_(start) {}

    /* Returns where it will be. */
    uint64_t add(const MachineCode &trampoline) {
        constexpr size_t alignment = 16;
        code_.resize((code_.size() + alignment - 1) / alignment * alignment);
        const uint64_t address = start_ + code_.size();
        code_.insert(code_.end(), trampoline.begin(), trampoline.end());
        return address;
    }

    [[nodiscard]] bool write(const Process &process) const {
        return code_.size() <= LoadedCore::trampolinesSize && process.writeVerified(start_, code_);
    }

  private:
    uint64_t start_;
    MachineCode code_;
};

/* A place that holds the address of a routine. */
struct Slot {
    const char *name;
    uint64_t address;
    uint64_t routine; /* in it now */

    [[nodiscard]] Patch patchTo(uint64_t trampoline) const {
        return {.name = name, .address = address, .before = copyBytes(routine), .after = copyBytes(trampoline)};
    }
};

std::optional<Slot> readSlot(const Game &game, const char *name, AddressId place) {
    const uint64_t address = game.address(place);
    const auto routine = game.process.read<uint64_t>(address);
    if (!routine) {
        log("hooks: could not read the ", name, " slot");
        return std::nullopt;
    }
    return Slot{.name = name, .address = address, .routine = *routine};
}

/* A slot must hold the game's own routine, or one outside the game that another tool put there and that the trampoline
 * will call in turn. */
bool isExpected(const Game &game, const Slot &slot, AddressId routine) {
    if (isExpectedIn(game, slot.routine, routine)) {
        return true;
    }
    log("hooks: the ", slot.name, " slot ", Hex{slot.address}, " holds ", Hex{slot.routine});
    return false;
}

/* The four slots that are hooked in either way. */
struct Slots {
    Slot pad;
    Slot render;
    Slot image;
    Slot sound;
};

std::optional<Slots> readSlots(const Game &game) {
    const std::optional<Slot> pad = readSlot(game, "controller", addresses::padSlot);
    const std::optional<Slot> render = readSlot(game, "render", addresses::acquireSlot);
    const std::optional<Slot> image = readSlot(game, "image", addresses::imageSlot);
    const std::optional<Slot> sound = readSlot(game, "sound", addresses::soundSlot);
    if (!pad || !render || !image || !sound || !isExpected(game, *render, addresses::acquireRoutine) ||
        !isExpected(game, *image, addresses::imageRoutine) || !isExpected(game, *sound, addresses::soundRoutine)) {
        return std::nullopt;
    }
    if (!isImportLoaded(pad->routine, game.base, game.address(addresses::padStub))) {
        log("hooks: the controller slot is empty again");
        return std::nullopt;
    }
    if (isInImage(game.base, pad->routine)) {
        log("hooks: another tool reads the controller at ", Hex{pad->routine}, ", it stays in use");
    }
    return Slots{.pad = *pad, .render = *render, .image = *image, .sound = *sound};
}

void undo(const Process &process, const std::vector<Patch> &patches, size_t count) {
    while (count-- > 0) {
        const Patch &patch = patches[count];
        if (!process.patch(patch.address, patch.before)) {
            log("hooks: could not restore the ", patch.name, " hook at ", Hex{patch.address});
        }
    }
}

bool applyAll(const Process &process, const std::vector<Patch> &patches) {
    for (size_t i = 0; i < patches.size(); i++) {
        if (!process.patch(patches[i].address, patches[i].after)) {
            undo(process, patches, i + 1);
            log("hooks: could not write the ", patches[i].name, " hook, undid them all");
            return false;
        }
    }
    return true;
}

/* A call to lock_acquire inside a native that scripts use all the time. */
struct CallSite {
    uint64_t address;
    CallCode code;

    [[nodiscard]] Patch patchTo(uint64_t target) const {
        return {.name = "frame",
                .address = address,
                .before = copyBytes(code),
                .after = copyBytes(encodeCall(address, target))};
    }
};

std::optional<CallSite> readCall(const Game &game, AddressId place, uint64_t trampolines) {
    const uint64_t address = game.address(place);
    const auto code = game.process.read<CallCode>(address);
    if (!code || !isCall(*code, address, game.address(addresses::lockAcquire))) {
        log("hooks: ", Hex{address}, " is not the expected call");
        return std::nullopt;
    }
    if (!isReachable(address, trampolines)) {
        log("hooks: the trampolines at ", Hex{trampolines}, " are too far away");
        return std::nullopt;
    }
    return CallSite{.address = address, .code = *code};
}

/* Adds the two trampolines for the controller. */
PadHook addPadHook(const Game &game, const Slot &pad, const LoadedCore &core, TrampolineWriter &trampolines) {
    PadHook hook = {
        .slot = pad.address,
        .system = game.process.libraryFunction("libScePad.sprx", "scePadReadState", "YndgXqQVV7c"),
        .trampoline = trampolines.add(padTrampoline(pad.routine, core.pad)),
    };
    if (hook.system != 0) {
        hook.direct = trampolines.add(padTrampoline(hook.system, core.pad));
    }
    log("hooks: the controller slot had ", Hex{pad.routine}, ", the console's function is ", Hex{hook.system});
    return hook;
}

} // namespace

std::optional<PadHook> installHooks(const Game &game, const LoadedCore &core) {
    const uint64_t lockAcquire = game.address(addresses::lockAcquire);
    const std::optional<CallSite> frame = readCall(game, addresses::frameHook, core.trampolines);
    const std::optional<CallSite> secondFrame = readCall(game, addresses::secondFrameHook, core.trampolines);
    if (!frame || !secondFrame) {
        return std::nullopt;
    }

    const std::optional<Slots> slots = readSlots(game);
    if (!slots) {
        return std::nullopt;
    }

    TrampolineWriter trampolines(core.trampolines);
    const uint64_t frameTarget = trampolines.add(frameTrampoline(lockAcquire, core.tick));
    const PadHook padHook = addPadHook(game, slots->pad, core, trampolines);
    const std::vector<Patch> patches = {
        frame->patchTo(frameTarget),
        secondFrame->patchTo(frameTarget),
        slots->pad.patchTo(padHook.trampoline),
        slots->render.patchTo(trampolines.add(renderTrampoline(slots->render.routine, core.render))),
        slots->image.patchTo(trampolines.add(imageTrampoline(slots->image.routine, core.image))),
        slots->sound.patchTo(trampolines.add(soundTrampoline(slots->sound.routine, core.sound))),
    };
    if (!trampolines.write(game.process)) {
        log("hooks: could not write the trampolines");
        return std::nullopt;
    }
    if (!applyAll(game.process, patches)) {
        return std::nullopt;
    }
    log("hooks: frame, controller, render, image and sound in place");
    return padHook;
}

std::optional<PadHook> installDataHooks(const Game &game, const LoadedCore &core) {
    const Process &process = game.process;
    const std::optional<Slots> slots = readSlots(game);
    if (!slots) {
        return std::nullopt;
    }
    struct Change {
        Slot slot;
        uint64_t trampoline;
    };
    const std::optional<Slot> script = readSlot(game, "script", addresses::scriptSlot);
    if (!script || !isExpected(game, *script, addresses::scriptRoutine)) {
        return std::nullopt;
    }
    TrampolineWriter trampolines(core.trampolines);
    const PadHook padHook = addPadHook(game, slots->pad, core, trampolines);
    /* The scripts come last, as the menu does nothing without them. Like the others, the tick comes after the routine
     * and leaves its result alone. */
    const std::array<Change, 5> changes = {{
        {slots->render, trampolines.add(renderTrampoline(slots->render.routine, core.render))},
        {slots->image, trampolines.add(imageTrampoline(slots->image.routine, core.image))},
        {slots->sound, trampolines.add(soundTrampoline(slots->sound.routine, core.sound))},
        {slots->pad, padHook.trampoline},
        {*script, trampolines.add(renderTrampoline(script->routine, core.tick))},
    }};
    if (!trampolines.write(process) || !process.makeRunnable(core.trampolines, core.codeSize)) {
        log("hooks: could not make the core run");
        return std::nullopt;
    }
    for (size_t i = 0; i < changes.size(); i++) {
        const Slot &slot = changes[i].slot;
        if (process.replaceAddress(slot.address, slot.routine, changes[i].trampoline)) {
            continue;
        }
        log("hooks: could not write the ", slot.name, " hook, undoing the others");
        while (i-- > 0) {
            static_cast<void>(
                process.replaceAddress(changes[i].slot.address, changes[i].trampoline, changes[i].slot.routine));
        }
        return std::nullopt;
    }
    log("hooks: script, controller, render, image and sound in place");
    return padHook;
}

} // namespace ol::loader
