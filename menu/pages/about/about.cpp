#include "about/about.hpp"

#include "ol_build.hpp"

using namespace ol;

namespace {

constexpr Item items[] = {
    Info(version::menuName, [](TextWriter &out) { out.append(version::menu); }),
    Info("Casmak by", [](TextWriter &out) { out.append("CeZeY22"); }),
    Info("Build ID", [](TextWriter &out) { out.append(version::build); }),
    Info("Base", [](TextWriter &out) { out.append(version::base); }),
    Info("Game", [](TextWriter &out) { out.append(gameVersion()); }),
    Info("Based on", [](TextWriter &out) { out.append("OpenLeonidaMenu by jamesst20"); }),
    Info("License", [](TextWriter &out) { out.append("MIT"); }),
};

} // namespace

const Page aboutPage = {
    .title = "About",
    .items = items,
    .note = [](TextWriter &out) { out.append("v", version::menu); },
};
