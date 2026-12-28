#include "ol_loader/game.hpp"

#include <algorithm>
#include <iterator>
#include <vector>

#include "ol_loader/log.hpp"
#include "ol_loader/verify.hpp"

namespace ol::loader {

namespace {

/* A native's handler has its uid as a constant where it complains about wrong arguments, which can be several KB in
 * (at most about 0x2990 seen). This reads in parts and stops at the first match, or at the first part that will not
 * read. Uids are unique, so running into the next handler cannot match by mistake. */
bool hasUid(const Process &process, uint64_t handler, uint64_t uid) {
    constexpr size_t longest = 0x3000;
    constexpr size_t part = 0x400;
    std::vector<uint8_t> code;
    while (code.size() < longest) {
        const size_t have = code.size();
        code.resize(have + part);
        if (!process.readBytes(handler + have, std::span(code).subspan(have))) {
            return false;
        }
        if (containsUid(code, uid)) {
            return true;
        }
    }
    return false;
}

bool isKnownNative(const Build &build, uint32_t index) {
    return offsetEntries[index].kind == OffsetKind::Native && build.value[index] != unknownOffset;
}

bool isInPlace(const Game &game, const Build &build, uint32_t index) {
    return hasUid(game.process, build.entry(index, game.base), offsetEntries[index].uid);
}

/* The routines that the game's data leads to, for when its code is hidden. */
struct KnownSlot {
    const char *name;
    AddressId place;
    AddressId routine;
};

constexpr KnownSlot knownSlots[] = {
    {.name = "script", .place = addresses::scriptSlot, .routine = addresses::scriptRoutine},
    {.name = "render", .place = addresses::acquireSlot, .routine = addresses::acquireRoutine},
    {.name = "image", .place = addresses::imageSlot, .routine = addresses::imageRoutine},
    {.name = "sound", .place = addresses::soundSlot, .routine = addresses::soundRoutine},
};

uint64_t valueOf(const Game &game, const KnownSlot &slot) {
    return game.process.readPointer(game.address(slot.place));
}

/* Each version has another amount of code. */
bool hasCodeSizeOf(const Game &game, const Build &build) {
    const uint64_t size = build.entry(addresses::codeEnd.index, game.base) - game.base;
    const std::vector<MemoryRange> memory = game.process.memory();
    const auto code = std::ranges::find(memory, game.base, &MemoryRange::start);
    return code != memory.end() && code->end == game.base + remote::wholePages(size);
}

/* Without a version that is known, the build whose code fits. checkGame then compares the rest of it. */
const Build *guessBuild(const Game &game) {
    for (const Build &build : builds) {
        const bool fits =
            game.process.hidesCode() ? hasCodeSizeOf(game, build) : isInPlace(game, build, natives::playerHandle.index);
        if (build.hasTitle(game.title) && fits) {
            return &build;
        }
    }
    return nullptr;
}

template <typename... Parts> std::string join(const Parts &...parts) {
    char text[256];
    TextWriter(text).append(detail::asText(parts)..., "");
    return text;
}

/* Whether the game's code and the controller's slot are as expected. */
void checkCode(GameCheck &check) {
    Game &game = check.game;
    int32_t total = 0;
    int32_t matched = 0;
    for (uint32_t i = 0; i < offsetCount; i++) {
        if (isKnownNative(*game.build, i)) {
            total++;
            matched += isInPlace(game, *game.build, i) ? 1 : 0;
        }
    }

    const uint64_t stubAddress = game.address(addresses::padStub);
    const uint64_t slotAddress = game.address(addresses::padSlot);
    const auto stub = game.process.read<ImportStub>(stubAddress);
    const auto slot = game.process.read<uint64_t>(slotAddress);
    const bool isStubGood = stub && isImportStub(*stub, stubAddress, slotAddress);
    const bool isSlotGood = slot && isImportLoaded(*slot, game.base, stubAddress);
    const bool isPadLoaded = game.process.libraryFunction("libScePad.sprx", "scePadReadState", "YndgXqQVV7c") != 0;

    check.state = matched == total && isStubGood && isSlotGood ? GameState::Ready : GameState::NotReady;
    check.detail = join(game.title, " ", game.build->version, ", pid ", game.process.id(), ", base ", Hex{game.base},
                        ": natives ", matched, "/", total, ", controller stub ", isStubGood ? "ok" : "MISMATCH",
                        ", slot ", isSlotGood ? "ok" : "not ready", isPadLoaded ? "" : " (scePadReadState not found)");
}

/* The same without reading any code. This sees less, so when the version is not a known one, a part of the routines has
 * to be the game's own: a value of another tool tells nothing about the version. */
void checkData(GameCheck &check, bool isListed) {
    constexpr int32_t fewestOwn = 2;
    const Game &game = check.game;
    const bool isSizeGood = hasCodeSizeOf(game, *game.build);
    const auto matched = static_cast<int32_t>(std::ranges::count_if(
        knownSlots, [&](const KnownSlot &slot) { return isExpectedIn(game, valueOf(game, slot), slot.routine); }));
    const auto total = static_cast<int32_t>(std::size(knownSlots));
    const auto own = static_cast<int32_t>(std::ranges::count_if(
        knownSlots, [&](const KnownSlot &slot) { return valueOf(game, slot) == game.address(slot.routine); }));
    const auto pad = game.process.read<uint64_t>(game.address(addresses::padSlot));
    const bool isPadGood = pad && isImportLoaded(*pad, game.base, game.address(addresses::padStub));

    const bool isEnough = isListed || own >= fewestOwn;
    check.state = isSizeGood && matched == total && isEnough && isPadGood ? GameState::Ready : GameState::NotReady;
    check.detail =
        join(game.title, " ", game.build->version, ", pid ", game.process.id(), ", base ", Hex{game.base},
             ": the code is hidden, its size ", isSizeGood ? "ok" : "MISMATCH", ", routines ", matched, "/", total,
             isEnough ? "" : " (too few of the game itself)", ", controller ", isPadGood ? "ok" : "not ready");
}

/* How far each build is from a version that is not supported. */
void logClosest(const Game &game) {
    for (const Build &build : builds) {
        if (game.process.hidesCode()) {
            log("probe: the size of the code is ", hasCodeSizeOf(game, build) ? "" : "not ", "that of ", build.version);
            continue;
        }
        int32_t total = 0;
        int32_t matched = 0;
        for (uint32_t i = 0; i < offsetCount; i++) {
            if (isKnownNative(build, i)) {
                total++;
                matched += isInPlace(game, build, i) ? 1 : 0;
            }
        }
        log("probe: natives as in ", build.version, ": ", matched, "/", total);
    }
}

} // namespace

bool isExpectedIn(const Game &game, uint64_t slotValue, AddressId routine) {
    /* Other tools map their code right behind the image. */
    constexpr uint64_t behindImage = 0xe880000;
    return slotValue == game.address(routine) ||
           (slotValue != 0 && (!isInImage(game.base, slotValue) || slotValue >= game.base + behindImage));
}

GameCheck checkGame() {
    GameCheck check;
    if (!gainDebuggerRights()) {
        check.detail = "could not gain debugger rights";
        return check;
    }
    const std::optional<RunningTitle> running = findRunningTitle(titleIds);
    if (!running) {
        check.detail = "the game is not running";
        return check;
    }

    Game &game = check.game;
    game.process = running->process;
    game.title = running->title;
    if (const std::optional<std::string> version = installedVersion(game.title)) {
        check.version = *version;
        game.build = findBuild(game.title, *version);
    }
    const bool isListed = game.build != nullptr;

    check.state = GameState::NotReady;
    game.base = game.process.base();
    if (game.base == 0) {
        check.detail = join("pid ", game.process.id(), " has no known map base");
        return check;
    }
    game.process.lookAtCode();
    if (!game.build) {
        game.build = guessBuild(game);
    }
    if (!game.build) {
        check.detail = join(game.title, " ", check.version.empty() ? "of an unknown version" : check.version,
                            " is not supported, and its code matches no supported version");
        return check;
    }
    if (game.process.hidesCode()) {
        checkData(check, isListed);
    } else {
        checkCode(check);
    }
    if (!isListed && check.state == GameState::Ready) {
        check.detail += join("; the game calls itself ", check.version.empty() ? "nothing" : check.version,
                             ", but its code is that of ", game.build->version);
    }
    return check;
}

void logMismatches(const Game &game) {
    if (game.base == 0) {
        return;
    }
    if (!game.build) {
        logClosest(game);
        return;
    }
    if (game.process.hidesCode()) {
        for (const KnownSlot &slot : knownSlots) {
            log("probe: the ", slot.name, " slot holds ", Hex{valueOf(game, slot)}, ", the routine is at ",
                Hex{game.address(slot.routine)});
        }
        return;
    }
    for (uint32_t i = 0; i < offsetCount; i++) {
        if (isKnownNative(*game.build, i) && !isInPlace(game, *game.build, i)) {
            log("probe: ", offsetEntries[i].name, " is not at ", Hex{game.build->value[i]});
        }
    }
}

} // namespace ol::loader
