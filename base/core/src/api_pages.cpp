#include "core/api_pages.hpp"

#include "core/page_tree.hpp"
#include "core/view.hpp"
#include "ol/feature.hpp"
#include "ol/game.hpp"
#include "ol/theme.hpp"

namespace ol {

namespace {

constexpr int32_t pathSize = ApiBox::Request::pathSize;

struct NamedButton {
    const char *name = nullptr;
    uint32_t button = 0;
    gfx::ButtonPicture picture = gfx::ButtonPicture::None;
};

constexpr NamedButton namedButtons[] = {
    {.name = "up", .button = buttons::padUp},
    {.name = "down", .button = buttons::padDown},
    {.name = "left", .button = buttons::padLeft, .picture = gfx::ButtonPicture::PadLeftRight},
    {.name = "right", .button = buttons::padRight, .picture = gfx::ButtonPicture::PadLeftRight},
    {.name = "cross", .button = buttons::cross, .picture = gfx::ButtonPicture::Cross},
    {.name = "circle", .button = buttons::circle, .picture = gfx::ButtonPicture::Circle},
    {.name = "square", .button = buttons::square, .picture = gfx::ButtonPicture::Square},
    {.name = "triangle", .button = buttons::triangle, .picture = gfx::ButtonPicture::Triangle},
    {.name = "l1", .button = buttons::l1},
    {.name = "r1", .button = buttons::r1},
    {.name = "r3", .button = buttons::r3, .picture = gfx::ButtonPicture::R3},
};

/* FNV-1a, which goes on from the hash of what came before. */
constexpr uint32_t hashStart = 0x811c9dc5;

uint32_t hashMore(uint32_t hash, const char *text) {
    for (; *text != '\0'; text++) {
        hash = (hash ^ static_cast<uint8_t>(*text)) * 0x01000193;
    }
    return hash;
}

uint32_t hashMore(uint32_t hash, uint32_t number) {
    return (hash ^ number) * 0x01000193;
}

const char *kindOf(const Item &item) {
    switch (item.kind()) {
    case ItemKind::Section:
        return "section";
    case ItemKind::Action:
        return "action";
    case ItemKind::Toggle:
        return "toggle";
    case ItemKind::Number:
    case ItemKind::Decimal:
        return "number";
    case ItemKind::Choice:
        return "choice";
    case ItemKind::Submenu:
        return item.confirmFunction() ? "action" : "page";
    case ItemKind::Info:
        return item.confirmFunction() ? "action" : "info";
    }
    return "info";
}

/* The range of a number and the names of a choice. */
void writeLimits(JsonWriter &json, const Item &item) {
    if (item.kind() == ItemKind::Number) {
        const auto &[value, range, unit] = item.number();
        json.field("min", range->min);
        json.field("max", range->max);
        json.field("step", range->step);
        json.field("decimals", 0);
        json.field("unit", unit);
    } else if (item.kind() == ItemKind::Decimal) {
        const auto &[value, range, unit] = item.decimal();
        json.field("min", range->min, range->decimals);
        json.field("max", range->max, range->decimals);
        json.field("step", range->step, range->decimals);
        json.field("decimals", range->decimals);
        json.field("unit", unit);
    } else if (item.kind() == ItemKind::Choice) {
        json.list("names", [&] {
            const Names &names = item.choice().names;
            for (int32_t i = 0; names[i]; i++) {
                json.value(names[i]);
            }
        });
    }
}

void writeButtons(JsonWriter &json, const Navigation &navigation) {
    Hints hints;
    fillHints(hints, navigation);
    const auto actionOf = [&hints](gfx::ButtonPicture picture) -> const char * {
        for (int32_t i = 0; i < hints.count; i++) {
            if (picture != gfx::ButtonPicture::None && hints.list[i].picture == picture) {
                return hints.list[i].action;
            }
        }
        return nullptr;
    };
    json.list("buttons", [&] {
        for (const NamedButton &named : namedButtons) {
            if (!navigation.isOpen() || (navigation.usedButtons() & named.button) == 0) {
                continue;
            }
            json.object([&] {
                json.field("button", named.name);
                if (const char *action = actionOf(named.picture)) {
                    json.field("does", action);
                }
            });
        }
    });
}

/* Takes the first name off a path. Returns false for one that is empty or too long. */
bool takeName(const char *&path, char (&name)[rowIdCapacity]) {
    TextWriter out(name);
    while (*path != '\0' && *path != pathDivider) {
        out.append(*path++);
    }
    if (*path == pathDivider) {
        path++;
    }
    return out.length() > 0 && !out.isFull();
}

bool isShown(const Navigation &navigation, const char *path) {
    char shown[pathSize];
    TextWriter out(shown);
    return navigation.isOpen() && writePathOf(out, navigation) && sameText(shown, path);
}

bool opensUnseen;

void openUnseen(const Page &page) {
    if (page.opened) {
        opensUnseen = true;
        page.opened(page);
        opensUnseen = false;
    }
}

} // namespace

bool isOpeningUnseen() {
    return opensUnseen;
}

ApiPage openApiPage(const Navigation &navigation, const char *path) {
    ApiPage found = {.page = &menuDefinition.firstPage};
    if (isShown(navigation, path)) {
        const auto levels = navigation.levels();
        found.page = navigation.top().page;
        for (int32_t i = 1; i < levels.size() && i <= ApiPage::mostSteps; i++) {
            found.steps[found.stepCount++] = levels[i].openedFrom;
        }
        return found;
    }
    while (true) {
        const Page &page = *found.page;
        openUnseen(page);
        if (*path == '\0') {
            return found;
        }
        char name[rowIdCapacity];
        const Item *const row = takeName(path, name) ? findRowById(page, name) : nullptr;
        if (!row || row->kind() != ItemKind::Submenu || !row->isAvailable() || found.stepCount == ApiPage::mostSteps) {
            return {};
        }
        found.steps[found.stepCount++] = static_cast<int32_t>(row - page.items.begin());
        found.page = &row->page();
    }
}

ShownRows::ShownRows(const Navigation &navigation)
    : navigation_(navigation), before_(hashOfRows(*navigation.top().page)) {}

ShownRows::~ShownRows() {
    if (hashOfRows(*navigation_.top().page) == before_) {
        return;
    }
    for (const Navigation::Level &level : navigation_.levels()) {
        openUnseen(*level.page);
    }
}

uint32_t hashOfRows(const Page &page) {
    uint32_t hash = hashMore(hashMore(hashStart, page.title), static_cast<uint32_t>(page.items.size()));
    for (const Item &item : page.items) {
        hash = hashMore(hashMore(hash, item.label()), static_cast<uint32_t>(item.kind()));
    }
    return hash;
}

uint32_t hashOfValue(const Item &item) {
    switch (item.kind()) {
    case ItemKind::Toggle:
        return item.toggle() ? 1 : 0;
    case ItemKind::Number:
        return static_cast<uint32_t>(*item.number().value);
    case ItemKind::Decimal:
        return __builtin_bit_cast(uint32_t, *item.decimal().value);
    case ItemKind::Choice:
        return static_cast<uint32_t>(*item.choice().index);
    default:
        return 0;
    }
}

bool writePathOf(TextWriter &out, const Navigation &navigation) {
    const auto levels = navigation.levels();
    for (int32_t i = 1; i < levels.size(); i++) {
        if (levels[i].id[0] == '\0') {
            return false;
        }
        if (i > 1) {
            out.append(pathDivider);
        }
        out.append(levels[i].id);
    }
    return true;
}

void writeValue(JsonWriter &json, const Item &item) {
    switch (item.kind()) {
    case ItemKind::Toggle:
        json.field("value", item.toggle());
        break;
    case ItemKind::Number:
        json.field("value", *item.number().value);
        break;
    case ItemKind::Decimal:
        json.field("value", *item.decimal().value, item.decimal().range->decimals);
        break;
    case ItemKind::Choice:
        json.field("value", *item.choice().index);
        break;
    case ItemKind::Info: {
        char text[256];
        TextWriter value(text);
        writeItemValue(item, value);
        json.field("value", value.text());
        break;
    }
    default:
        break;
    }
}

void writeRow(JsonWriter &json, const Page &page, const Item &item, const char *id, const char *path) {
    json.field("id", id);
    json.field("kind", kindOf(item));
    json.field("label", item.label());
    if (item.explanation()) {
        json.field("about", item.explanation());
    }
    if (const Texture picture = page.picture ? page.picture(item) : Texture{}; picture.name != 0) {
        char name[24];
        TextWriter(name).append(Hex{picture.name}); /* as text, as it is too long for a number in most languages */
        json.field("picture", static_cast<const char *>(name));
    }
    if (item.isAvailable()) {
        writeValue(json, item);
        writeLimits(json, item);
    } else {
        json.field("available", false);
    }
    const bool hasValue = item.kind() == ItemKind::Number || item.kind() == ItemKind::Decimal ||
                          item.kind() == ItemKind::Choice || item.kind() == ItemKind::Toggle;
    if (hasValue && item.confirmFunction()) {
        json.field("press", true);
    }
    if (item.kind() == ItemKind::Submenu && !item.confirmFunction() && path) {
        char below[pathSize];
        TextWriter out(below);
        out.append(path);
        if (*path != '\0') {
            out.append(pathDivider);
        }
        out.append(id);
        json.field("path", out.text());
        if (!hasSameRows(item.page())) {
            json.field("changes", true);
        }
    }
}

void writePage(JsonWriter &json, const Page &page, const char *path) {
    if (path) {
        json.field("path", path);
    } else {
        json.none("path");
    }
    json.field("title", page.title);
    if (!hasSameRows(page)) {
        json.field("changes", true);
    }
    RowIds ids;
    json.list("rows", [&] {
        for (const Item &item : page.items) {
            json.object([&] {
                if (item.kind() == ItemKind::Section) {
                    json.field("kind", "section");
                    json.field("label", item.label());
                    return;
                }
                char id[rowIdCapacity];
                TextWriter out(id);
                ids.write(out, item);
                writeRow(json, page, item, id, path);
            });
        }
    });
}

void writeSelected(JsonWriter &json, const Navigation &navigation) {
    const Navigation::Level &level = navigation.top();
    const List<const Item> items = level.page->items;
    if (navigation.isOpen() && items.contains(level.cursor) && items[level.cursor].kind() != ItemKind::Section) {
        char id[rowIdCapacity];
        TextWriter out(id);
        writeRowId(out, *level.page, items[level.cursor]);
        json.field("selected", out.text());
    } else {
        json.none("selected");
    }
    writeButtons(json, navigation);
}

void writeMenu(JsonWriter &json, const Navigation &navigation) {
    const bool hasCategories = config.theme.style == static_cast<int32_t>(MenuStyle::Categories);
    json.field("inGame", isInPlay());
    json.field("open", navigation.isOpen());
    json.field("layout", hasCategories ? "categories" : "classic");
    writeSelected(json, navigation);
    if (!navigation.isOpen()) {
        return;
    }
    char path[pathSize];
    TextWriter out(path);
    const bool hasPath = writePathOf(out, navigation);
    writePage(json, *navigation.top().page, hasPath ? path : nullptr);
}

uint32_t buttonCalled(const char *name) {
    for (const NamedButton &named : namedButtons) {
        if (sameText(named.name, name)) {
            return named.button;
        }
    }
    return 0;
}

} // namespace ol
