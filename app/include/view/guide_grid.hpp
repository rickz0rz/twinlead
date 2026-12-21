// The grid of the guide: one row for each channel, and the programs of the channel on a time line.
//
// The grid draws itself with NanoVG and moves its own focus. Borealis sees one focusable view.
// The first column has the channel cells. Select one to see the details of the channel. The other
// cells are programs. Select one to see its details.

#pragma once

#include <utility>

#include <borealis.hpp>
#include <functional>
#include <optional>
#include <unordered_map>
#include <vector>

#include "twinlead/models.hpp"
#include "ui/touch.hpp"

namespace twinlead {

struct GuideRow {
    twinlead::GuideChannelInfo channel;
    std::vector<twinlead::Airing> airings;  // In time order.
};

// A time range of the guide data: from the first value until the second, in Unix seconds.
using TimeRange = std::pair<int64_t, int64_t>;

class GuideGrid : public brls::View {
public:
    GuideGrid();
    static brls::View* create() { return new GuideGrid(); }

    // Replaces the rows. loaded is the list of the time ranges that the guide has, in time order.
    // The grid keeps the focused row number when it can. With resetFocus, the focus goes to the
    // program on now in the first row.
    void setRows(std::vector<GuideRow> rows, int64_t start, std::vector<TimeRange> loaded, bool resetFocus = false);
    // Adds the airings of a guide request for the time range from..until.
    void addAirings(const std::vector<twinlead::GuideChannel>& more, int64_t from, int64_t until);
    // Moves the time line and the focus to the time, in the focused row. When the guide does not
    // have the time yet, the focus goes to the program when its data comes.
    void jumpTo(int64_t time);
    // The time of the focus, or the time at the left edge when the channel cell has the focus.
    int64_t focusTime() const { return focusColumn >= 0 ? cursorTime : std::max(cursorTime, windowStart); }
    // The text above the channel column, for example the name of the channel filter. highlight
    // shows it in the color of the text, not in the secondary color.
    void setCornerText(const std::string& text, bool highlight);
    // The text in the middle of the row area when the grid has no rows, for example for a filter
    // with no channels. A line break starts a new line.
    void setEmptyText(const std::string& text);
    // The recording jobs of the server. An airing with a job gets a red mark. A skipped job
    // gets a red ring.
    void setJobs(const std::vector<twinlead::RecordingJob>& jobs);

    // Moves the focus to the airing on now in the row, and scrolls the row and the time line to it.
    void focusRowAt(size_t row);
    // Moves the focus to the row at the same time, as up and down do.
    void moveToRow(size_t row);

    const std::vector<GuideRow>& getRows() const { return rows; }
    size_t focusedRowIndex() const { return focusRow; }
    // The focused airing, or null when the channel cell has the focus.
    const twinlead::Airing* focusedAiring() const;
    // The airing of the row that is on now, or null.
    const twinlead::Airing* airingOnNow(size_t row) const;

    std::function<void()> onFocusChange;
    std::function<void(size_t row)> onWatch;
    // Called first when A is pressed. When it gives true, A does nothing else.
    std::function<bool()> onConfirm;
    std::function<void(size_t row)> onChannel;
    std::function<void(size_t row, const twinlead::Airing& airing)> onDetails;
    // Called when the screen or the focus comes near a time that the guide does not have. needed
    // is the first such time. The gap goes from gapStart to gapEnd, the start of the next loaded
    // range. gapEnd is INT64_MAX after the last range.
    std::function<void(int64_t gapStart, int64_t needed, int64_t gapEnd)> onNeedMore;
    // Called when the filter name in the corner or in the side tab is tapped.
    std::function<void()> onFilters;
    // Up on the first row. Without it, the highlight shakes.
    std::function<void()> onTopEdge;

    void draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
              brls::FrameContext* ctx) override;

private:
    void moveRow(int delta);
    void moveColumn(int delta);
    int airingIndexAt(const GuideRow& row, int64_t time) const;
    void focusChanged();
    int visibleRows();
    // Asks for the first time from..until (and some time after it) that the guide does not have.
    void checkNeedMore(int64_t from, int64_t until);
    // True when a loaded range has the time.
    bool isLoaded(int64_t time) const;
    // The first and the last time from..until that no loaded range has, or -1.
    int64_t firstUnloaded(int64_t from, int64_t until) const;
    int64_t lastUnloaded(int64_t from, int64_t until) const;
    // Focuses the airing at cursorTime in the focused row, or the channel cell when the guide
    // does not have that time.
    void focusCursorTime();

    // Touch: a tap focuses and opens a cell. A vertical drag scrolls the rows, and a horizontal
    // drag moves the time line in steps of 30 minutes when the finger comes up.
    void tapAt(brls::Point point);
    void dragRows(const touch::Drag& drag, bool ended);
    void dragTime(const touch::Drag& drag, bool ended);
    // Keeps the focused row in the rows on the screen.
    void keepFocusVisible();

    void drawRuler(NVGcontext* vg, float x, float y, float width);
    // The vertical tab with the filter name, on the left of the rows.
    void drawSideTab(NVGcontext* vg, float x, float y, float height);
    void drawRow(NVGcontext* vg, size_t index, float x, float y, float width);
    // Draws one program cell and its title. grow makes the focused cell larger on each side.
    void drawAiring(NVGcontext* vg, const twinlead::Airing& airing, float left, float y, float cellWidth,
                    float programX, float scale, bool focused, float grow);
    // Draws the glossy focus that drawRow left for the end, so that it is on top of the other cells.
    void drawPendingFocus(NVGcontext* vg);

    struct PendingFocus {
        size_t row;
        size_t airing;
        float left;
        float y;
        float cellWidth;
        float programX;
        float programWidth;
        float scale;
    };
    std::optional<PendingFocus> pendingFocus;

    std::vector<GuideRow> rows;
    std::string cornerText;
    std::string emptyText;
    bool cornerHighlight = false;
    size_t focusRow = 0;
    int focusColumn = -1;  // An index into the airings of the row, or -1 for the channel cell.
    size_t topRow = 0;
    int64_t cursorTime = 0;   // The time that up and down keep.
    int64_t windowStart = 0;  // The time at the left edge of the program area.
    int64_t visibleSeconds = 90 * 60;  // The time range on the screen. draw() sets it.
    int64_t guideStart = 0;   // The earliest time that the grid can show.
    std::vector<TimeRange> loaded;
    // True after jumpTo() to a time that the guide did not have.
    bool jumpPending = false;
    // The key is "<channel>@<start time>". The value is true for a skipped job.
    std::unordered_map<std::string, bool> marks;

    // The places of the last draw, for touch.
    struct Layout {
        float x = 0;         // The left edge of the view (and of the side tab).
        float gridX = 0;     // The left edge of the channel cells.
        float rulerY = 0;    // The top of the times.
        float rowsY = 0;     // The top of the first row.
        float programX = 0;  // The left edge of the programs.
        float scale = 1;     // Pixels for each second.
        size_t rowCount = 0; // The number of rows on the screen.
    } layout;
    size_t dragTopRow = 0;  // The first row on the screen when the drag started.
};

// Adds later airings to the rows, from a guide request that starts at the end of the airings
// that the rows have. Channels that are not in the rows are ignored.
void addAiringsToRows(std::vector<GuideRow>& rows, const std::vector<twinlead::GuideChannel>& more);
// Adds the range to the list and joins the ranges that touch or overlap. The list stays in order.
void addTimeRange(std::vector<TimeRange>& ranges, TimeRange range);

// Compares guide numbers such as "4.1" and "4.10" by their numeric parts.
bool channelNumberLess(const std::string& a, const std::string& b);

// Draws a focused row as the guide draws its focused program, in the focus style of the theme.
// The Library uses it, so that the focus looks the same on all screens.
void drawFocusedRow(NVGcontext* vg, float x, float y, float width, float height);

// The color of the ring around a focused tile. In the glossy style (MC7), it is the edge color of
// the focused program, so that the tile looks like the guide. In the other styles, it is the fill
// color of the focused program.
NVGcolor focusRingColor();

}  // namespace twinlead
