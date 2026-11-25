#include "canvas.h"

#include <cwchar>

namespace mt {

Canvas::Canvas() : w_(0), h_(0), mono_(false) {}

void Canvas::resize(int cols, int rows) {
    w_ = cols < 1 ? 1 : cols;
    h_ = rows < 1 ? 1 : rows;
    cells_.assign(static_cast<size_t>(w_) * h_, Cell());
    clear(Style());
}

void Canvas::clear(const Style& st) {
    Cell blank;
    blank.ch = L' ';
    blank.st = st;
    std::fill(cells_.begin(), cells_.end(), blank);
}

void Canvas::set(int x, int y, wchar_t ch, const Style& st) {
    if (!inside(x, y)) return;
    Cell& c = at(x, y);
    c.ch = ch;
    c.st = st;
}

void Canvas::text(int x, int y, const std::wstring& s, const Style& st) {
    for (size_t i = 0; i < s.size(); ++i) {
        int px = x + static_cast<int>(i);
        if (px >= w_) break;
        set(px, y, s[i], st);
    }
}

void Canvas::textRight(int xRight, int y, const std::wstring& s, const Style& st) {
    int x = xRight - static_cast<int>(s.size()) + 1;
    text(x, y, s, st);
}

void Canvas::fill(int x, int y, int w, int h, wchar_t ch, const Style& st) {
    for (int yy = y; yy < y + h; ++yy)
        for (int xx = x; xx < x + w; ++xx) set(xx, yy, ch, st);
}

void Canvas::dim(int x, int y, int w, int h, double factor) {
    for (int yy = y; yy < y + h; ++yy) {
        for (int xx = x; xx < x + w; ++xx) {
            if (!inside(xx, yy)) continue;
            Cell& c = at(xx, yy);
            c.st.fg = lerpColor(c.st.fg, theme::bg, factor);
            c.st.bg = lerpColor(c.st.bg, theme::bg, factor);
        }
    }
}

void Canvas::hline(int x, int y, int w, wchar_t ch, const Style& st) {
    for (int i = 0; i < w; ++i) set(x + i, y, ch, st);
}

void Canvas::vline(int x, int y, int h, wchar_t ch, const Style& st) {
    for (int i = 0; i < h; ++i) set(x, y + i, ch, st);
}

void Canvas::box(int x, int y, int w, int h, const Style& bs, const std::wstring& title,
                 const Style& ts, const std::wstring& rightLabel, const Style& rs) {
    if (w < 2 || h < 2) return;
    const int x2 = x + w - 1;
    const int y2 = y + h - 1;

    hline(x + 1, y, w - 2, glyph::H, bs);
    hline(x + 1, y2, w - 2, glyph::H, bs);
    vline(x, y + 1, h - 2, glyph::V, bs);
    vline(x2, y + 1, h - 2, glyph::V, bs);
    set(x, y, glyph::TL, bs);
    set(x2, y, glyph::TR, bs);
    set(x, y2, glyph::BL, bs);
    set(x2, y2, glyph::BR, bs);

    int cursor = x + 2;
    if (!title.empty() && w > 6) {
        std::wstring t = L" " + elide(title, w - 8) + L" ";
        if (static_cast<int>(t.size()) <= w - 4) {
            text(cursor, y, t, ts);
            cursor += static_cast<int>(t.size());
        }
    }
    if (!rightLabel.empty() && w > 10) {
        int labelW = static_cast<int>(rightLabel.size()) + 2;
        int lx = x2 - 1 - labelW + 1;
        if (lx > cursor + 1) {
            std::wstring t = L" " + rightLabel + L" ";
            text(lx, y, t, rs);
        }
    }
}

std::wstring Canvas::rowPlain(int y) const {
    std::wstring out;
    if (y < 0 || y >= h_) return out;
    out.reserve(static_cast<size_t>(w_));
    for (int x = 0; x < w_; ++x) out += at(x, y).ch;
    return out;
}

std::wstring Canvas::rowAnsi(int y) const {
    std::wstring out;
    if (y < 0 || y >= h_) return out;
    out.reserve(static_cast<size_t>(w_) * 4);

    bool have = false;
    uint32_t curFg = 0, curBg = 0;
    bool curBold = false;
    
    for (int x = 0; x < w_; ++x) {
        const Cell& c = at(x, y);
        bool changed = !have || c.st.fg != curFg || c.st.bg != curBg || c.st.bold != curBold;
        if (changed) {
            if (mono_) {
                if (!have || c.st.bold != curBold) {
                    out += c.st.bold ? L"\x1b[1m" : L"\x1b[0m";
                    curBold = c.st.bold;
                }
            } else {
                int fr = (c.st.fg >> 16) & 0xFF, fg = (c.st.fg >> 8) & 0xFF,
                    fb = c.st.fg & 0xFF;
                int br = (c.st.bg >> 16) & 0xFF, bg = (c.st.bg >> 8) & 0xFF,
                    bb = c.st.bg & 0xFF;
                out += L"\x1b[0";
                if (c.st.bold) out += L";1";
                out += L";38;2;" + intToW(fr) + L";" + intToW(fg) + L";" +
                       intToW(fb) + L";48;2;" + intToW(br) + L";" +
                       intToW(bg) + L";" + intToW(bb) + L"m";
                curFg = c.st.fg;
                curBg = c.st.bg;
                curBold = c.st.bold;
                have = true;
            }
        }
        out += c.ch;
    }
    out += L"\x1b[0m";
    return out;
}

}  // namespace mt



