#include <algorithm>
#include <cstddef>
#include <string>

#include <dlfcn.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#include <ps5/kernel.h>

#include "ol_build.hpp"
#include "ol_loader/code_hooks.hpp"
#include "ol_loader/files.hpp"
#include "ol_loader/inject.hpp"
#include "ol_loader/local_address.hpp"
#include "ol_loader/log.hpp"
#include "ol_loader/menu_api.hpp"
#include "ol_loader/music_player.hpp"
#include "ol_loader/pad_guard.hpp"
#include "ol_loader/remote.hpp"
#include "ol_loader/verify.hpp"
#include "ol_loader/wait.hpp"
#include "ol_version.hpp"

extern "C" {
int32_t sceKernelGetCpuTemperature(int32_t *degrees);
int32_t sceKernelGetSocSensorTemperature(int32_t sensor, int32_t *degrees);
}

using namespace ol;
using namespace ol::loader;

namespace {

/* In percent. Only one of the system's libraries has the function, and it may not be there. */
std::optional<int32_t> readFanSpeed() {
    using GetDuty = int32_t(uint16_t *duty, void *details);
    constexpr int32_t fullDuty = 1024;
    static auto *const getDuty = [] {
        void *const library = dlopen("libkernel_sys.sprx", RTLD_LAZY);
        return reinterpret_cast<GetDuty *>(library ? dlsym(library, "sceKernelGetCurrentFanDuty") : nullptr);
    }();
    uint16_t duty = 0;
    std::array<uint64_t, 16> details = {}; /* not known what it writes there */
    if (!getDuty || getDuty(&duty, details.data()) != 0 || duty > fullDuty) {
        return std::nullopt;
    }
    return (duty * 100 + (fullDuty / 2)) / fullDuty;
}

/* Does the file work for the core, which leaves its log and settings in the shared block. */
class CoreMailbox {
  public:
    CoreMailbox(const Process &process, uint64_t shared) : process_(process), shared_(shared) {}

    void poll() {
        copyLog();
        copySettings();
        if (polls_++ % pollsBetweenReadings == 0) {
            tellReadings();
            logDiagnostics();
        }
    }

  private:
    static constexpr uint32_t pollsBetweenReadings = 40;

    /* The next time will do when a write fails. */
    void tellReadings() const {
        constexpr int32_t firstSensor = 0;
        int32_t cpu = 0;
        int32_t chip = 0;
        if (sceKernelGetCpuTemperature(&cpu) == 0) {
            static_cast<void>(process_.write(shared_ + offsetof(SharedBlock, cpuTemperature), bytesOf(cpu)));
        }
        if (sceKernelGetSocSensorTemperature(firstSensor, &chip) == 0) {
            static_cast<void>(process_.write(shared_ + offsetof(SharedBlock, chipTemperature), bytesOf(chip)));
        }
        if (const auto fan = readFanSpeed()) {
            static_cast<void>(process_.write(shared_ + offsetof(SharedBlock, fanSpeed), bytesOf(*fan)));
        }
    }

    /* When something changed, and once a minute. The log stays small, however long the game runs. */
    void logDiagnostics() {
        constexpr uint32_t quietTurns = 30;
        constexpr uint32_t mostLines = 500;
        const auto now = process_.read<Diagnostics>(shared_ + offsetof(SharedBlock, diagnostics));
        if (!now || diagnosticLines_ >= mostLines) {
            return;
        }
        const Diagnostics &last = diagnostics_;
        const bool isChanged = now->comboPresses != last.comboPresses || now->timesOpened != last.timesOpened ||
                               now->isInPlay != last.isInPlay || now->isHudReady != last.isHudReady ||
                               now->isPaused != last.isPaused || now->isMenuOpen != last.isMenuOpen;
        if (!isChanged && ++quietTurns_ < quietTurns) {
            return;
        }
        quietTurns_ = 0;
        diagnosticLines_++;
        diagnostics_ = *now;
        log("diag: frames ", now->frames, ", pad reads ", now->padReads, ", buttons seen ", Hex{now->buttonsSeen},
            ", open buttons pressed ", now->comboPresses, ", opened ", now->timesOpened, ", in play ",
            int{now->isInPlay}, ", hud ready ", int{now->isHudReady}, ", paused ", int{now->isPaused}, ", menu open ",
            int{now->isMenuOpen});
    }

    [[nodiscard]] std::optional<uint32_t> readNumber(size_t place) const {
        return process_.read<uint32_t>(shared_ + place);
    }

    void copyLog() {
        using Line = std::array<char, SharedBlock::logLineSize>;
        constexpr uint32_t lineCount = SharedBlock::logLineCount;
        const uint32_t tail = readNumber(offsetof(SharedBlock, logTail)).value_or(0);
        if (tail <= logSeen_) {
            return;
        }
        for (uint32_t i = std::max(logSeen_, tail > lineCount ? tail - lineCount : 0); i < tail; i++) {
            const uint64_t place = offsetof(SharedBlock, logLines) + ((i % lineCount) * sizeof(Line));
            auto line = process_.read<Line>(shared_ + place);
            if (!line) {
                break;
            }
            line->back() = '\0';
            log("core: ", line->data());
        }
        logSeen_ = tail;
    }

    void copySettings() {
        const uint32_t sequence = readNumber(offsetof(SharedBlock, settingsSequence)).value_or(settingsSeen_);
        const uint32_t length = readNumber(offsetof(SharedBlock, settingsLength)).value_or(0);
        if (sequence == settingsSeen_ || length > SharedBlock::settingsCapacity) {
            return;
        }
        std::string text(length, '\0');
        const std::span bytes(reinterpret_cast<uint8_t *>(text.data()), text.size());
        if (!process_.readBytes(shared_ + offsetof(SharedBlock, settings), bytes)) {
            return;
        }
        const SettingsCopy copy = {
            .sequence = sequence,
            .text = text,
            .sequenceAfter = readNumber(offsetof(SharedBlock, settingsSequence)).value_or(0),
            .magic = readNumber(offsetof(SharedBlock, magic)).value_or(0),
        };
        if (!copy.isWhole()) {
            return;
        }
        if (replaceFile(files::settings, text)) {
            log("settings saved (", length, " bytes)");
        } else {
            log("settings: could not write ", files::settings);
        }
        settingsSeen_ = sequence;
    }

    Process process_;
    uint64_t shared_;
    uint32_t logSeen_ = 0;
    uint32_t settingsSeen_ = 0;
    uint32_t polls_ = 0;
    Diagnostics diagnostics_ = {};
    uint32_t quietTurns_ = 0;
    uint32_t diagnosticLines_ = 0;
};

/* Tells the player what to open on a phone, each time that other programs are allowed. */
void tellAddress(const MenuApi &api, uint16_t &lastPort) {
    const uint16_t port = api.port();
    if (port == lastPort) {
        return;
    }
    lastPort = port;
    if (port == 0) {
        return;
    }
    const std::string address = localAddress();
    log("api: the page for phones is at http://", address.empty() ? "<no network>" : address, ":", port);
    if (address.empty()) {
        notify("The console has no network, so no phone can use the menu.");
    } else {
        notify("On your phone, open http://", address, ":", port);
    }
}

/* A waiting loader is easy to send twice, and two of them would both patch the game. The lock goes
 * away with the process that holds it. */
bool isOnlyLoader() {
    mkdir(files::folder, 0777);
    const int file = open(files::lock, O_CREAT | O_RDWR, 0666);
    return file < 0 || flock(file, LOCK_EX | LOCK_NB) == 0;
}

/* Until story mode is up, also when the game closes on the way there and starts again. */
std::optional<Game> waitForStory() {
    while (std::optional<Game> game = waitForGame()) {
        switch (waitForStoryMode(*game)) {
        case StoryWait::Ready:
            return game;
        case StoryWait::GameClosed:
            break;
        case StoryWait::TimedOut:
            notify("Story mode did not start. Send the menu again.");
            return std::nullopt;
        }
    }
    return std::nullopt;
}

/* It may still be starting when the loader is sent. Only call this in story mode: a game that is still starting does
 * not expect calls from outside. */
bool waitForRemoteCalls(const Process &process) {
    constexpr int mostSeconds = 20;
    for (int i = 0; i < mostSeconds; i++) {
        if (remote::isAvailable(process.id())) {
            return true;
        }
        if (i == 0) {
            log("wait: the game hides its code, and kstuff does not answer yet");
        }
        sleep(1);
    }
    return false;
}

struct Injected {
    LoadedCore core;
    PadHook pad;
};

std::optional<Injected> inject(Game &game) {
    const bool isHidden = game.process.hidesCode();
    const std::optional<LoadedCore> core = loadCore(game);
    if (!core) {
        return std::nullopt;
    }
    const std::optional<PadHook> pad = isHidden ? installDataHooks(game, *core) : installHooks(game, *core);
    return pad ? std::optional(Injected{.core = *core, .pad = *pad}) : std::nullopt;
}

} // namespace

int main() {
    const bool isOnly = isOnlyLoader();
    /* Otherwise the log is still in use by the other loader. */
    if (isOnly) {
        startNewLog();
    }
    log(version::menuName, " ", version::menu, " (base ", version::base, "), Build ID ", version::build, ", firmware ",
        Hex{kernel_get_fw_version()});
    if (!isOnly) {
        log("another loader is already running; exiting");
        notify("Already running.");
        return 0;
    }

    std::optional<Game> game = waitForStory();
    if (!game) {
        return 0;
    }
    if (game->process.hidesCode() && !waitForRemoteCalls(game->process)) {
        log("wait: no answer from kstuff; nothing was written");
        notify("This copy of the game needs kstuff. Load it, then send the menu again.");
        return 1;
    }

    const std::optional<Injected> injected = inject(*game);
    if (!injected) {
        notify("The menu could not be loaded. See loader.log.");
        return 1;
    }

    const LoadedCore &core = injected->core;
    CoreMailbox mailbox(game->process, core.shared);
    const CodeHooks codeHooks(game->process, core.shared + offsetof(SharedBlock, codeHooks), core.codeHooks);
    MusicPlayer music(game->process, core.shared + offsetof(SharedBlock, music), files::music);
    PadGuard padGuard(game->process, injected->pad);
    MenuApi api(game->process, core.shared + offsetof(SharedBlock, api));
    uint16_t apiPort = 0;
    constexpr uint32_t stepsBetweenPolls = 5;
    constexpr uint32_t stepsBetweenPadChecks = 50;
    for (uint32_t step = 0; !game->process.isGone(); step++) {
        const bool isPollDue = step % stepsBetweenPolls == 0;
        if (isPollDue) {
            mailbox.poll();
            codeHooks.poll();
        }
        if (step % stepsBetweenPadChecks == 0) {
            padGuard.poll();
        }
        api.poll();
        tellAddress(api, apiPort);
        if (isPollDue || music.isPlaying()) {
            music.poll();
        }
        usleep(10'000);
    }
    log("game exited");
    return 0;
}
