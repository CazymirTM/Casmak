#include "ol_loader/frame_source.hpp"

#include "ol_loader/log.hpp"
#include "ol_loader/verify.hpp"

namespace ol::loader {

namespace {

template <typename T> std::vector<uint8_t> copyBytes(const T &value) {
    const Bytes bytes = bytesOf(value);
    return {bytes.begin(), bytes.end()};
}

} // namespace

std::vector<uint8_t> FrameSource::leadingTo(uint64_t target) const {
    return kind == Kind::Call ? copyBytes(encodeCall(address, target)) : copyBytes(target);
}

std::optional<FrameSource> findScriptSource(const Game &game) {
    const uint64_t address = game.address(addresses::scriptSlot);
    const uint64_t routine = game.process.readPointer(address);
    if (!isExpectedIn(game, routine, addresses::scriptRoutine)) {
        log("frames: the script slot ", Hex{address}, " holds ", Hex{routine});
        return std::nullopt;
    }
    return FrameSource{.kind = FrameSource::Kind::Slot, .address = address, .routine = routine};
}

std::vector<FrameSource> findFrameSources(const Game &game) {
    const uint64_t lockAcquire = game.address(addresses::lockAcquire);
    std::vector<FrameSource> calls;
    for (const AddressId place : {addresses::frameHook, addresses::secondFrameHook}) {
        const uint64_t address = game.address(place);
        const CallCode code = game.process.read<CallCode>(address).value_or(CallCode{});
        if (!isCall(code, address, lockAcquire)) {
            log("frames: the call at ", Hex{address}, " was changed, using the scripts instead");
            const std::optional<FrameSource> scripts = findScriptSource(game);
            return scripts ? std::vector{*scripts} : std::vector<FrameSource>{};
        }
        calls.push_back({.kind = FrameSource::Kind::Call, .address = address, .routine = lockAcquire});
    }
    return calls;
}

} // namespace ol::loader
