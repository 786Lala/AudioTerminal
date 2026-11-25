// canvas.h - off-screen cell grid with a tiny drawing API.
#pragma once

#include "common.h"

namespace mt {

struct Cell {
    wchar_t ch;
    Style st;
    Cell() : ch(L' '), st() {}
};

class Canvas {
public:
    Canvas();

    void resize(int cols, int rows);
    int width() const { return w_; }
    int height() const { return h_; }

    void clear(const Style& st);
    void set(int x, int y, wchar_t ch, const Style& st);
    void text(int x, int y, const std::wstring& s, const Style& st);
    void textRight(int xRight, int y, const std::wstring& s, const Style& st);
    void fill(int x, int y, int w, int h, wchar_t ch, const Style& st);
    // Darken what is already drawn (used by modal overlays).
    void dim(int x, int y, int w, int h, double factor);

    // Draw a single line box; optionally embeds a title in the top border and
    // a right-aligned label. Returns nothing; callers know the content inset.
    void box(int x, int y, int w, int h, const Style& borderStyle,
             const std::wstring& title = std::wstring(),
             const Style& titleStyle = Style(),
             const std::wstring& rightLabel = std::wstring(),
             const Style& rightStyle = Style());

    void hline(int x, int y, int w, wchar_t ch, const Style& st);
    void vline(int x, int y, int h, wchar_t ch, const Style& st);

    // Serialize one row with SGR escapes (truecolor) or bold-only in mono mode.
    std::wstring rowAnsi(int y) const;
    std::wstring rowPlain(int y) const;

    void setMono(bool mono) { mono_ = mono; }
    bool mono() const { return mono_; }

private:
    int w_, h_;
    std::vector<Cell> cells_;
    bool mono_;

    bool inside(int x, int y) const { return x >= 0 && y >= 0 && x < w_ && y < h_; }
    Cell& at(int x, int y) { return cells_[static_cast<size_t>(y) * w_ + x]; }
    const Cell& at(int x, int y) const { return cells_[static_cast<size_t>(y) * w_ + x]; }
};

}  // namespace mt
