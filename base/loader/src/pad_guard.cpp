#include "ol_loader/pad_guard.hpp"

#include "ol_loader/log.hpp"

namespace ol::loader {

PadGuard::State PadGuard::poll() {
    if (state_ != State::GivenUp) {
        const auto routine = process_.read<uint64_t>(hook_.slot);
        state_ = routine ? check(*routine) : State::Unknown;
    }
    return state_;
}

PadGuard::State PadGuard::check(uint64_t routine) {
    if (routine == hook_.trampoline || routine == hook_.direct) {
        return State::InPlace;
    }
    if (routine != hook_.system || hook_.direct == 0) {
        if (routine != other_) {
            other_ = routine;
            log("pad: the controller slot now leads to ", Hex{routine}, " of another tool, it stays in use");
        }
        return State::Replaced;
    }
    /* The other tool may be in the middle of its work, so this waits until the next look. */
    if (state_ != State::Removed) {
        log("pad: another tool took the menu off the controller");
        return State::Removed;
    }
    if (repairs_ >= mostRepairs) {
        log("pad: it happened ", repairs_, " times, the menu gives up the controller");
        return State::GivenUp;
    }
    repairs_++;
    const bool isWritten = process_.hidesCode() ? process_.replaceAddress(hook_.slot, hook_.system, hook_.direct)
                                                : process_.patch(hook_.slot, bytesOf(hook_.direct));
    if (!isWritten) {
        log("pad: could not put the menu back on the controller");
        return State::Unknown;
    }
    log("pad: the menu is back on the controller, time ", repairs_);
    return State::Restored;
}

} // namespace ol::loader
