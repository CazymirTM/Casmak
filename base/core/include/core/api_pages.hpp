#pragma once

#include "core/api_box.hpp"
#include "core/json.hpp"
#include "core/nav.hpp"
#include "core/row_id.hpp"

/* Pages as other programs see them. */

namespace ol {

/* A path has the names of the rows that lead to a page, with this between them. */
inline constexpr char pathDivider = '/';

struct ApiPage {
    static constexpr int32_t mostSteps = 9;

    const Page *page = nullptr; /* nullptr when it is not there any more */
    int32_t steps[mostSteps] = {};
    int32_t stepCount = 0;
};

/* Goes there like the player would, but not on the screen. Some pages share the room for their rows, so the one on the
 * screen may have others afterwards: see ShownRows. The one on the screen itself is not opened again. */
ApiPage openApiPage(const Navigation &navigation, const char *path);

/* Whether a page is being opened that the player does not see. What it has to say is not for them. */
bool isOpeningUnseen();

/* Brings back the rows of the page on the screen, if they changed while this existed. */
class ShownRows {
  public:
    explicit ShownRows(const Navigation &navigation);
    ~ShownRows();
    ShownRows(const ShownRows &) = delete;
    ShownRows &operator=(const ShownRows &) = delete;

  private:
    const Navigation &navigation_;
    uint32_t before_;
};

/* Changes when a page has other rows, whatever their values are. */
uint32_t hashOfRows(const Page &page);

/* Changes with the value of a row. Always 0 for one without. */
uint32_t hashOfValue(const Item &item);

/* Empty for the first page. Returns false for a page that no row leads to, such as what a search found. */
bool writePathOf(TextWriter &out, const Navigation &navigation);

/* The fields that say what a row is and has. */
void writeRow(JsonWriter &json, const Page &page, const Item &item, const char *id, const char *path);
void writeValue(JsonWriter &json, const Item &item);

/* The title and the rows. `path` is nullptr for a page that no row leads to. */
void writePage(JsonWriter &json, const Page &page, const char *path);

/* What the player sees: the page, the row under the cursor and the buttons. */
void writeMenu(JsonWriter &json, const Navigation &navigation);
void writeSelected(JsonWriter &json, const Navigation &navigation);

/* The button that another program calls this, or 0. */
uint32_t buttonCalled(const char *name);

} // namespace ol
