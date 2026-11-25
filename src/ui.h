// ui.h - layout + renderer entry point.
#pragma once

#include <string>

#include "canvas.h"
#include "common.h"

namespace mt {

class App;

struct Rect {
    int x, y, w, h;
    Rect() : x(0), y(0), w(0), h(0) {}
    Rect(int xx, int yy, int ww, int hh) : x(xx), y(yy), w(ww), h(hh) {}
    bool contains(int px, int py) const {
        return px >= x && py >= y && px < x + w && py < y + h;
    }
    bool valid() const { return w > 0 && h > 0; }
};

struct Layout {
    int cols, rows;
    bool wide;
    int contentTop;
    int contentBottom;
    Rect playlist;
    Rect now;
    Rect list;         // visible track rows
    int listFirstRow;  // canvas row of the first track
    int listRows;
    int searchRow;
    Rect progress;     // clickable seek bar
    Rect volume;       // clickable volume gauge
    int statusRow;

    Layout()
        : cols(0), rows(0), wide(false), contentTop(0), contentBottom(0), listFirstRow(0),
          listRows(0), searchRow(-1), statusRow(0) {}
};

void computeLayout(Layout& layout, int cols, int rows, bool showSearch);
void renderApp(Canvas& canvas, const App& app);

}  // namespace mt
