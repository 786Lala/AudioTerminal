#include "ui.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "app.h"

namespace mt {

namespace {

const uint32_t kPillPlayingBg = rgb(0x10, 0x2e, 0x2b);
const uint32_t kPillPausedBg = rgb(0x33, 0x27, 0x10);
const uint32_t kPillStoppedBg = rgb(0x18, 0x20, 0x2a);

struct Hint {
    const wchar_t* key;
    const wchar_t* label;
};

const Hint kHints[] = {
    {L"SPACE", L"play/pause"},   {L"\u2190\u2192", L"seek"},   {L"\u2191\u2193", L"select"},
    {L"ENTER", L"play"},         {L"T", L"sort"},               {L"B", L"playlists"},
    {L"dd", L"delete"},          {L"re", L"rename"},            {L"C", L"segment"},
    {L"N/P", L"track"},          {L"+/-", L"volume"},           {L"/", L"filter"},
    {L"U", L"YouTube"},          {L"?", L"help"},               {L"Q", L"quit"},
};

const Hint kSearchHints[] = {
    {L"TYPE", L"to filter"}, {L"ENTER", L"apply"}, {L"ESC", L"clear"},
    {L"\u2191\u2193", L"browse"}, {L"BKSP", L"delete"},
};

const Hint kUrlHints[] = {
    {L"PASTE", L"link"}, {L"ENTER", L"download"}, {L"ESC", L"cancel"},
};

const Hint kDownloadHints[] = {
    {L"DOWNLOADING", L"audio will play when ready"}, {L"Q", L"quit"},
};

const Hint kDeleteHints[] = {
    {L"Y", L"delete file"}, {L"N", L"cancel"}, {L"ESC", L"cancel"},
};

const Hint kSegmentHints[] = {
    {L"TYPE", L"ss / mm:ss / hh:mm:ss"},
    {L"ENTER", L"next / set"},
    {L"ESC", L"cancel"},
};

const Hint kRenameHints[] = {
    {L"TYPE", L"new name"},
    {L"ENTER", L"rename"},
    {L"ESC", L"cancel"},
};

std::wstring repeatLabel(RepeatMode m) {
    switch (m) {
        case kRepeatAll:
            return L"REPEAT ALL";
        case kRepeatOne:
            return L"REPEAT ONE";
        default:
            return L"REPEAT OFF";
    }
}

void drawGradientText(Canvas& c, int x, int y, const std::wstring& s, uint32_t from,
                      uint32_t to, bool bold) {
    int n = static_cast<int>(s.size());
    for (int i = 0; i < n; ++i) {
        double t = n > 1 ? static_cast<double>(i) / (n - 1) : 0.0;
        c.set(x + i, y, s[static_cast<size_t>(i)],
              Style(lerpColor(from, to, t), theme::panelAlt, bold));
    }
}

std::wstring joinNonEmpty(const std::wstring& a, const std::wstring& b) {
    if (a.empty()) return b;
    if (b.empty()) return a;
    return a + L" " + glyph::DOT + L" " + b;
}

std::vector<std::wstring> wrapText(const std::wstring& s, int width, int maxLines) {
    std::vector<std::wstring> lines;
    if (width <= 0 || maxLines <= 0) return lines;
    std::wstring current;
    size_t i = 0;
    while (i < s.size()) {
        size_t j = i;
        while (j < s.size() && s[j] != L' ') ++j;
        std::wstring word = s.substr(i, j - i);
        std::wstring candidate = current.empty() ? word : current + L" " + word;
        if (static_cast<int>(candidate.size()) <= width) {
            current = candidate;
        } else {
            if (!current.empty()) {
                lines.push_back(current);
                current.clear();
                if (static_cast<int>(lines.size()) >= maxLines) break;
            }
            if (static_cast<int>(word.size()) > width)
                current = elide(word, width);
            else
                current = word;
        }
        i = j;
        while (i < s.size() && s[i] == L' ') ++i;
        if (static_cast<int>(lines.size()) >= maxLines) break;
    }
    if (!current.empty() && static_cast<int>(lines.size()) < maxLines) lines.push_back(current);
    if (lines.size() == static_cast<size_t>(maxLines)) {
        // mark truncation when there is more text
        bool more = false;
        size_t consumed = 0;
        for (size_t k = 0; k < lines.size(); ++k) consumed += lines[k].size() + 1;
        if (consumed < s.size()) more = true;
        if (more) {
            std::wstring last = lines.back();
            while (static_cast<int>(last.size()) >= width) last.erase(last.size() - 1);
            lines.back() = elide(last + L"\u2026", width);
        }
    }
    return lines;
}

void drawHints(Canvas& c, int y, const Hint* hints, int count, int x, int maxX) {
    Style keySt(theme::text, theme::bg, true);
    Style labelSt(theme::textFaint, theme::bg);
    for (int i = 0; i < count; ++i) {
        std::wstring key = hints[i].key;
        std::wstring label = hints[i].label;
        int need = static_cast<int>(key.size()) + 1 + static_cast<int>(label.size()) + 2;
        if (x + need > maxX) break;
        c.text(x, y, key, keySt);
        x += static_cast<int>(key.size()) + 1;
        c.text(x, y, label, labelSt);
        x += static_cast<int>(label.size()) + 2;
    }
}

void drawTooSmall(Canvas& c) {
    Style st(theme::textDim, theme::bg);
    std::wstring msg = L"Terminal too small";
    std::wstring hint = L"Resize to at least 44 x 12";
    c.fill(0, 0, c.width(), c.height(), L' ', Style(theme::text, theme::bg));
    c.text((c.width() - static_cast<int>(msg.size())) / 2, c.height() / 2 - 1, msg,
           Style(theme::accent, theme::bg, true));
    c.text((c.width() - static_cast<int>(hint.size())) / 2, c.height() / 2 + 1, hint,
           Style(theme::textFaint, theme::bg));
}

void drawHeader(Canvas& c, const App& app) {
    int w = c.width();
    const Style bar(theme::text, theme::panelAlt);
    c.fill(0, 0, w, 1, L' ', bar);

    c.set(1, 0, glyph::NOTE, Style(theme::accent2, theme::panelAlt, true));
    drawGradientText(c, 3, 0, L"MINITUNE", theme::accent, theme::accent3, true);
    int x = 3 + 8;
    c.text(x, 0, L" v1.0", Style(theme::textFaint, theme::panelAlt));
    x += 8;

    int rightLimit = w - 2;
    std::wstring clock = app.clockText();
    int clockX = rightLimit - static_cast<int>(clock.size());
    c.text(clockX, 0, clock, Style(theme::text, theme::panelAlt, true));
    rightLimit = clockX - 2;

    std::wstring count = formatTime(app.totalDuration()) + L" TOTAL";
    if (w >= 84) {
        int cx = rightLimit - static_cast<int>(count.size());
        c.text(cx, 0, count, Style(theme::textFaint, theme::panelAlt));
        rightLimit = cx - 2;
    }
    if (app.silentMode && w >= 70) {
        std::wstring silent = L"SILENT MODE";
        int sx = rightLimit - static_cast<int>(silent.size());
        if (sx > x) {
            c.text(sx, 0, silent, Style(theme::accent2, theme::panelAlt, true));
            rightLimit = sx - 2;
        }
    }

    if (w >= 64 && rightLimit - x > 8) {
        c.text(x, 0, L"\u00B7", Style(theme::borderHi, theme::panelAlt));
        x += 2;
        int avail = rightLimit - x;
        if (avail > 6) {
            // Full path when it fits, otherwise just the folder name: a path
            // chopped off in the middle of "Documents" reads like noise.
            std::wstring label = app.folder;
            if (static_cast<int>(label.size()) > avail) {
                size_t slash = label.find_last_of(L"\\/");
                if (slash != std::wstring::npos && slash + 1 < label.size())
                    label = label.substr(slash + 1);
                label = elide(label, avail);
            }
            c.text(x, 0, label, Style(theme::textFaint, theme::panelAlt));
        }
    }
}

// Geometry for the now-playing panel, shared by the renderer and hit testing.
struct NowGeometry {
    int ix, iy, iw, ih;
    bool compact;
    int badgeRow;
    int titleRow;
    int artistRow;
    int albumRow;
    int metaBottom;
    int miniRow;
    int modeRow;
    int barRow;
    int timesRow;
    int visTop;
    int visBottom;
    int upNextRow;

    NowGeometry()
        : ix(0), iy(0), iw(0), ih(0), compact(false), badgeRow(0), titleRow(0), artistRow(-1),
          albumRow(-1), metaBottom(0), miniRow(-1), modeRow(-1), barRow(0), timesRow(-1),
          visTop(0), visBottom(-1), upNextRow(-1) {}
};

NowGeometry nowGeometry(const Rect& b) {
    NowGeometry g;
    g.ix = b.x + 1;
    g.iy = b.y + 1;
    g.iw = b.w - 2;
    g.ih = b.h - 2;
    g.compact = g.ih < 14;
    g.badgeRow = g.iy;

    if (!g.compact) {
        g.titleRow = g.iy + 2;
        int titleLines = g.ih >= 19 ? 2 : 1;
        g.artistRow = g.titleRow + titleLines;
        g.albumRow = g.artistRow + 1;
        g.metaBottom = g.albumRow;

        g.modeRow = b.y + b.h - 2;
        g.barRow = g.modeRow - 2;
        g.timesRow = g.barRow - 1;
        g.visBottom = g.timesRow - 2;
        g.visTop = g.metaBottom + 1;
        // Reserve a line for "up next" only when the visualizer keeps some room.
        int upRow = g.metaBottom + 2;
        if (upRow + 4 <= g.visBottom) {
            g.upNextRow = upRow;
            g.visTop = upRow + 2;
        }
        if (g.visBottom - g.visTop < 2) g.visTop = g.visBottom + 1;
    } else {
        g.titleRow = g.iy + 1;
        g.artistRow = g.ih >= 4 ? g.iy + 2 : -1;
        g.metaBottom = g.artistRow >= 0 ? g.artistRow : g.titleRow;
        g.modeRow = g.ih >= 6 ? b.y + b.h - 2 : -1;
        g.barRow = g.modeRow >= 0 ? g.modeRow - 1 : b.y + b.h - 2;
        if (g.barRow < g.metaBottom + 2) g.barRow = g.metaBottom + 2;
        int limit = b.y + b.h - 2;
        if (g.barRow > limit) g.barRow = limit;
        g.miniRow = (g.barRow - 1 > g.metaBottom) ? g.barRow - 1 : -1;
    }
    return g;
}

void drawEmptyState(Canvas& c, const App& app) {
    const Rect& list = app.layout.list;
    if (list.w < 20 || list.h < 4) return;

    std::vector<std::wstring> lines;
    std::vector<Style> styles;
    if (!app.scanError.empty()) {
        lines.push_back(L"No music folder");
        styles.push_back(Style(theme::danger, theme::panel, true));
        std::vector<std::wstring> wrapped = wrapText(app.scanError, list.w - 6, 3);
        for (size_t i = 0; i < wrapped.size(); ++i) {
            lines.push_back(wrapped[i]);
            styles.push_back(Style(theme::textDim, theme::panel));
        }
        lines.push_back(L"");
        styles.push_back(Style(theme::text, theme::panel));
        lines.push_back(L"Run:  minitune <folder>");
        styles.push_back(Style(theme::textFaint, theme::panel));
    } else {
        lines.push_back(L"No music found here");
        styles.push_back(Style(theme::text, theme::panel, true));
        lines.push_back(L"");
        styles.push_back(Style(theme::text, theme::panel));
        lines.push_back(L"Add .mp3  .flac  .wav  .ogg files to:");
        styles.push_back(Style(theme::textDim, theme::panel));
        lines.push_back(elide(app.folder, list.w - 6));
        styles.push_back(Style(theme::accent2, theme::panel));
        lines.push_back(L"");
        styles.push_back(Style(theme::text, theme::panel));
        lines.push_back(L"F5 rescan    U YouTube link    Q quit");
        styles.push_back(Style(theme::textFaint, theme::panel));
    }

    int total = static_cast<int>(lines.size());
    int y = list.y + (list.h - total) / 2;
    if (y < list.y) y = list.y;
    for (int i = 0; i < total && y + i < list.y + list.h; ++i) {
        if (lines[static_cast<size_t>(i)].empty()) continue;
        int x = list.x + (list.w - static_cast<int>(lines[static_cast<size_t>(i)].size())) / 2;
        if (x < list.x + 1) x = list.x + 1;
        c.text(x, y + i, lines[static_cast<size_t>(i)], styles[static_cast<size_t>(i)]);
    }
}

void drawUrlBar(Canvas& c, const App& app, const Rect& b, int y) {
    Style bg(theme::text, theme::panelAlt);
    c.fill(b.x + 1, y, b.w - 2, 1, L' ', bg);

    if (app.download.busy()) {
        static const wchar_t kSpin[4] = {L'|', L'/', L'-', L'\\'};
        int frame = static_cast<int>(app.download.elapsed() * 8.0) & 3;
        std::wstring what = app.download.isSpotify()
                                ? L" DOWNLOADING SPOTIFY"
                                : (app.download.isPlaylist() ? L" DOWNLOADING PLAYLIST"
                                                             : L" DOWNLOADING");
        std::wstring label = std::wstring(1, kSpin[frame]) + what;
        c.text(b.x + 2, y, label, Style(theme::accent2, theme::panelAlt, true));
        int x = b.x + 3 + static_cast<int>(label.size());
        int avail = b.x + b.w - 3 - x;
        if (avail > 8) {
            std::wstring detail = app.download.isSpotify()
                                      ? L"matching tracks on YouTube"
                                      : (app.download.isPlaylist() ? L"fetching every track"
                                                                   : L"fetching audio");
            c.text(x, y, elide(detail, avail), Style(theme::textDim, theme::panelAlt));
        }
        std::wstring secs = intToW(static_cast<long long>(app.download.elapsed())) + L"s";
        c.textRight(b.x + b.w - 3, y, secs, Style(theme::textFaint, theme::panelAlt));
        return;
    }

    c.text(b.x + 2, y, L"URL", Style(theme::accent3, theme::panelAlt, true));

    int qx = b.x + 6;
    int rightSpace = b.w >= 54 ? 28 : 0;
    int queryMax = b.w - 2 - 6 - rightSpace;
    if (queryMax < 4) queryMax = 4;

    if (app.urlInput.empty()) {
        c.text(qx, y, elide(L"paste a YouTube or Spotify link", queryMax),
               Style(theme::textFaint, theme::panelAlt));
    } else {
        c.text(qx, y, elide(app.urlInput, queryMax), Style(theme::text, theme::panelAlt, true));
    }
    std::wstring shown = elide(app.urlInput, queryMax);
    int cx = qx + static_cast<int>(shown.size());
    if (cx >= qx + queryMax) cx = qx + queryMax - 1;
    c.set(cx, y, glyph::CURSOR, Style(theme::accent3, theme::panelAlt));

    if (b.w >= 54)
        c.textRight(b.x + b.w - 3, y, L"ENTER download  ESC cancel",
                    Style(theme::textFaint, theme::panelAlt));
}

void drawSegmentBar(Canvas& c, const App& app, const Rect& b, int y) {
    Style bg(theme::text, theme::panelAlt);
    c.fill(b.x + 1, y, b.w - 2, 1, L' ', bg);

    bool startStage = app.segmentStage == 0;
    std::wstring label = startStage ? L"START" : L"END";
    c.text(b.x + 2, y, label,
           Style(startStage ? theme::accent : theme::accent2, theme::panelAlt, true));

    int qx = b.x + 8;
    int rightSpace = b.w >= 58 ? 30 : 0;
    int queryMax = b.w - 2 - 6 - rightSpace;
    if (queryMax < 4) queryMax = 4;

    if (app.segmentInput.empty()) {
        c.text(qx, y, elide(L"timestamp (ss, mm:ss, hh:mm:ss)", queryMax),
               Style(theme::textFaint, theme::panelAlt));
    } else {
        c.text(qx, y, elide(app.segmentInput, queryMax),
               Style(theme::text, theme::panelAlt, true));
    }
    std::wstring shown = elide(app.segmentInput, queryMax);
    int cx = qx + static_cast<int>(shown.size());
    if (cx >= qx + queryMax) cx = qx + queryMax - 1;
    c.set(cx, y, glyph::CURSOR, Style(theme::accent, theme::panelAlt));

    if (b.w >= 58) {
        std::wstring hint =
            startStage ? L"ENTER next  ESC cancel" : L"ENTER set  ESC cancel";
        c.textRight(b.x + b.w - 3, y, hint, Style(theme::textFaint, theme::panelAlt));
    }
}

void drawRenameBar(Canvas& c, const App& app, const Rect& b, int y) {
    Style bg(theme::text, theme::panelAlt);
    c.fill(b.x + 1, y, b.w - 2, 1, L' ', bg);

    c.text(b.x + 2, y, L"RENAME", Style(theme::accent2, theme::panelAlt, true));

    int qx = b.x + 9;
    int rightSpace = b.w >= 54 ? 28 : 0;
    int queryMax = b.w - 2 - 9 - rightSpace;
    if (queryMax < 4) queryMax = 4;

    if (app.renameInput.empty()) {
        c.text(qx, y, elide(L"enter a new name", queryMax),
               Style(theme::textFaint, theme::panelAlt));
    } else {
        c.text(qx, y, elide(app.renameInput, queryMax),
               Style(theme::text, theme::panelAlt, true));
    }
    std::wstring shown = elide(app.renameInput, queryMax);
    int cx = qx + static_cast<int>(shown.size());
    if (cx >= qx + queryMax) cx = qx + queryMax - 1;
    c.set(cx, y, glyph::CURSOR, Style(theme::accent2, theme::panelAlt));

    if (b.w >= 54)
        c.textRight(b.x + b.w - 3, y, L"ENTER rename  ESC cancel",
                    Style(theme::textFaint, theme::panelAlt));
}

void drawPlaylist(Canvas& c, const App& app) {
    const Layout& L = app.layout;
    const Rect& b = L.playlist;
    if (!b.valid()) return;

    c.fill(b.x + 1, b.y + 1, b.w - 2, b.h - 2, L' ', Style(theme::text, theme::panel));

    bool inPlaylist = app.activePlaylist >= 0 &&
                      app.activePlaylist < static_cast<int>(app.playlists.size());
    std::wstring title = L"PLAYLIST";
    if (inPlaylist) {
        title += L" " + std::wstring(1, glyph::DOT) + L" " +
                 app.playlists[static_cast<size_t>(app.activePlaylist)].name;
    }

    std::wstring rightLabel;
    if (!app.query.empty())
        rightLabel = intToW(static_cast<long long>(app.view.size())) + L" MATCHES";
    else
        rightLabel = intToW(static_cast<long long>(app.view.size())) + L" TRACKS";
    rightLabel += L" " + std::wstring(1, glyph::DOT) + L" " +
                  sortModeLabel(app.sortMode, app.sortAscending);

    c.box(b.x, b.y, b.w, b.h, Style(theme::border, theme::bg), title,
          Style(theme::textDim, theme::bg, true), rightLabel, Style(theme::textFaint, theme::bg));

    if (L.searchRow >= 0) {
        bool showFilter = (app.searching || !app.query.empty()) && !app.enteringUrl;
        if (app.renaming) {
            drawRenameBar(c, app, b, L.searchRow);
        } else if (app.enteringSegment) {
            drawSegmentBar(c, app, b, L.searchRow);
        } else if (showFilter) {
            int y = L.searchRow;
            Style bg(theme::text, theme::panelAlt);
            c.fill(b.x + 1, y, b.w - 2, 1, L' ', bg);
            c.text(b.x + 2, y, L"/", Style(theme::accent, theme::panelAlt, true));

            int qx = b.x + 4;
            int rightSpace = 18;
            int queryMax = b.w - 2 - 4 - rightSpace;
            if (queryMax < 4) queryMax = 4;

            if (app.query.empty()) {
                c.text(qx, y, L"filter by title, artist or album",
                       Style(theme::textFaint, theme::panelAlt));
            } else {
                c.text(qx, y, elide(app.query, queryMax),
                       Style(theme::text, theme::panelAlt, true));
            }
            if (app.searching) {
                int cx = qx + static_cast<int>(app.query.size());
                if (cx >= qx + queryMax) cx = qx + queryMax - 1;
                c.set(cx, y, glyph::CURSOR, Style(theme::accent, theme::panelAlt));
            }

            std::wstring hint = app.searching ? L"ENTER apply  ESC clear" : L"ESC clear";
            if (b.w >= 50)
                c.textRight(b.x + b.w - 3, y, hint, Style(theme::textFaint, theme::panelAlt));
        } else {
            drawUrlBar(c, app, b, L.searchRow);
        }
    }

    if (app.tracks.empty()) {
        drawEmptyState(c, app);
        return;
    }
    if (app.view.empty()) {
        std::wstring msg;
        if (!app.query.empty())
            msg = L"No matches for \"" + app.query + L"\"";
        else if (inPlaylist)
            msg = L"This playlist has no tracks";
        else
            msg = L"No tracks";
        int y = L.list.y + L.list.h / 2;
        c.text(L.list.x + (L.list.w - static_cast<int>(msg.size())) / 2, y,
               elide(msg, L.list.w - 2), Style(theme::textDim, theme::panel));
        return;
    }

    int innerX = b.x + 1;
    int innerW = b.w - 2;
    int padX = innerX;
    int markerX = innerX + 1;
    int numW = app.tracks.size() > 99 ? 3 : 2;
    int numX = markerX + 2;
    int titleX = numX + numW + 1;

    int durX = innerX + innerW - 6;
    int listenW = 0;
    int listenX = -1;
    if (innerW >= 64) {
        listenW = 6;
        listenX = durX - 2 - listenW;
    }

    int contentRight = listenX >= 0 ? listenX - 2 : durX - 2;
    int artistW = innerW >= 60 ? 14 : 0;
    int artistX = contentRight - artistW + 1;
    int titleEnd = artistW > 0 ? artistX - 2 : contentRight;
    int titleW = titleEnd - titleX + 1;
    if (titleW < 12) {
        artistW = 0;
        artistX = 0;
        titleEnd = contentRight;
        titleW = titleEnd - titleX + 1;
    }
    if (titleW < 4) return;

    for (int i = 0; i < L.listRows; ++i) {
        int vi = app.scroll + i;
        int y = L.listFirstRow + i;
        if (vi < 0 || vi >= static_cast<int>(app.view.size())) break;

        int ti = static_cast<int>(app.view[static_cast<size_t>(vi)]);
        const Track& t = app.tracks[static_cast<size_t>(ti)];
        bool isSel = (vi == app.selected);
        bool isCur = (ti == app.current);

        uint32_t rowBgColor = isSel ? theme::selBg : theme::panel;
        if (isSel) {
            c.fill(innerX, y, innerW, 1, L' ', Style(theme::text, theme::selBg));
            c.set(padX, y, glyph::SEL, Style(theme::accent, theme::selBg));
        }

        Style numSt(isSel ? theme::textDim : theme::textFaint, rowBgColor);
        Style titleSt(theme::text, rowBgColor);
        Style artistSt(theme::textDim, rowBgColor);
        Style durSt(theme::textFaint, rowBgColor);
        if (isCur) {
            titleSt = Style(theme::accent, rowBgColor, true);
            durSt = Style(theme::accent, rowBgColor);
            numSt = Style(theme::textDim, rowBgColor);
        } else if (isSel) {
            titleSt = Style(theme::text, rowBgColor, true);
        }

        std::wstring number = padLeft(intToW(ti + 1), numW, L'0');
        c.text(numX, y, number, numSt);

        if (isCur) {
            c.set(markerX, y, app.audio.isPlaying() ? glyph::PLAY : glyph::PAUSE,
                  Style(theme::accent, rowBgColor, true));
        }

        c.text(titleX, y, elide(t.displayTitle(), titleW), titleSt);
        if (artistW > 0)
            c.text(artistX, y, elide(t.displayArtist(), artistW), artistSt);
        if (listenX >= 0) {
            std::wstring listened = formatListened(t.listened);
            Style listenSt(isCur ? theme::accent2 : theme::textFaint, rowBgColor);
            c.text(listenX + listenW - static_cast<int>(listened.size()), y, listened,
                   listenSt);
        }
        c.text(durX, y, formatTimeList(t.duration), durSt);
    }

    // Scrollbar on the right border.
    int total = static_cast<int>(app.view.size());
    if (total > L.listRows && L.listRows > 1) {
        int barX = b.x + b.w - 1;
        int thumbH = L.listRows * L.listRows / total;
        if (thumbH < 2) thumbH = 2;
        int maxScroll = total - L.listRows;
        int pos = maxScroll > 0 ? app.scroll * (L.listRows - thumbH) / maxScroll : 0;
        for (int i = 0; i < L.listRows; ++i) {
            bool thumb = i >= pos && i < pos + thumbH;
            c.set(barX, L.listFirstRow + i, thumb ? glyph::BLOCK : glyph::SHADE,
                  Style(thumb ? theme::accent : theme::borderHi, theme::bg));
        }
    }
}

void drawProgress(Canvas& c, const App& app, const Rect& b, int barRow, int timesRow) {
    int ix = b.x + 1;
    int iw = b.w - 2;
    if (iw < 8) return;

    double dur = app.audio.isLoaded() ? app.audio.duration() : 0.0;
    double pos = app.audio.isLoaded() ? app.audio.position() : 0.0;
    bool loaded = app.audio.isLoaded();

    if (timesRow >= 0) {
        c.text(ix + 1, timesRow, loaded ? formatTime(pos) : L"--:--",
               Style(theme::accent, theme::panel, true));
        c.textRight(b.x + b.w - 3, timesRow, loaded ? formatTime(dur) : L"--:--",
                    Style(theme::textFaint, theme::panel));
    }

    int barX = ix + 1;
    int barW = iw - 2;
    if (barW < 4) return;
    int filled = 0;
    if (dur > 0.0) {
        double frac = pos / dur;
        if (frac < 0.0) frac = 0.0;
        if (frac > 1.0) frac = 1.0;
        filled = static_cast<int>(frac * barW + 0.5);
        if (filled > barW) filled = barW;
    }

    for (int i = 0; i < barW; ++i) {
        if (i < filled) {
            double t = static_cast<double>(i) / (barW - 1);
            uint32_t col;
            if (t < 0.55)
                col = lerpColor(theme::accent3, theme::accent, t / 0.55);
            else
                col = lerpColor(theme::accent, theme::accent2, (t - 0.55) / 0.45);
            c.set(barX + i, barRow, glyph::BLOCK, Style(col, theme::panel));
        } else {
            c.set(barX + i, barRow, glyph::H, Style(theme::border, theme::panel));
        }
    }
    // Soft playhead.
    if (filled < barW && filled > 0) {
        c.set(barX + filled, barRow, glyph::BLOCK,
              Style(theme::text, theme::panel, true));
    }
}

void drawSpectrum(Canvas& c, const App& app, int x, int y, int w, int h) {
    if (h <= 0 || w <= 0) return;

    if (app.silentMode) {
        std::wstring msg = L"AUDIO OUTPUT UNAVAILABLE";
        if (w > static_cast<int>(msg.size())) {
            c.text(x + (w - static_cast<int>(msg.size())) / 2, y + h / 2, msg,
                   Style(theme::textFaint, theme::panel));
        }
        return;
    }

    // baseline
    for (int i = 0; i < w; ++i)
        c.set(x + i, y + h - 1, glyph::BARS[0], Style(theme::border, theme::panel));

    int bands = w;
    if (bands > 64) bands = 64;
    if (bands < 8) bands = 8;
    if (bands > static_cast<int>(app.levels.size())) bands = static_cast<int>(app.levels.size());

    int x0 = x + (w - bands) / 2;
    if (x0 < x) x0 = x;

    for (int b = 0; b < bands; ++b) {
        int lo = b * static_cast<int>(app.levels.size()) / bands;
        int hi = (b + 1) * static_cast<int>(app.levels.size()) / bands;
        if (hi <= lo) hi = lo + 1;
        float lvl = 0.0f;
        for (int k = lo; k < hi && k < static_cast<int>(app.levels.size()); ++k)
            if (app.levels[static_cast<size_t>(k)] > lvl) lvl = app.levels[static_cast<size_t>(k)];

        double cellH = static_cast<double>(lvl) * h;
        int full = static_cast<int>(cellH);
        double frac = cellH - full;
        int bx = x0 + b;

        for (int row = 0; row < h; ++row) {
            wchar_t ch = 0;
            if (row < full) {
                ch = glyph::BLOCK;
            } else if (row == full && frac > 0.12) {
                int idx = static_cast<int>(frac * 8.0) - 1;
                if (idx < 0) idx = 0;
                if (idx > 7) idx = 7;
                ch = glyph::BARS[idx];
            }
            if (!ch) continue;
            double t = h > 1 ? static_cast<double>(row) / (h - 1) : 1.0;
            uint32_t col;
            if (t < 0.5)
                col = lerpColor(theme::accent3, theme::accent, t / 0.5);
            else
                col = lerpColor(theme::accent, theme::accent2, (t - 0.5) / 0.5);
            c.set(bx, y + h - 1 - row, ch, Style(col, theme::panel));
        }
    }
}

void drawMiniSpectrum(Canvas& c, const App& app, int x, int y, int w) {
    if (app.silentMode || w < 8) return;
    int bands = static_cast<int>(app.levels.size());
    for (int b = 0; b < w; ++b) {
        int idx = b * bands / w;
        if (idx >= static_cast<int>(app.levels.size())) idx = static_cast<int>(app.levels.size()) - 1;
        float lvl = app.levels[static_cast<size_t>(idx)];
        int step = static_cast<int>(lvl * 7.99f);
        if (step < 0) step = 0;
        double t = w > 1 ? static_cast<double>(b) / (w - 1) : 0.0;
        uint32_t col = lerpColor(theme::accent3, theme::accent2, t);
        c.set(x + b, y, lvl > 0.02f ? glyph::BARS[step] : glyph::BARS[0],
              Style(lvl > 0.02f ? col : theme::border, theme::panel));
    }
}

void drawModes(Canvas& c, const App& app, const NowGeometry& g, const Rect& b) {
    if (g.modeRow <= g.barRow || g.modeRow >= b.y + b.h - 1) return;
    int mx = g.ix + 1;
    std::wstring rep = repeatLabel(app.repeat);
    c.text(mx, g.modeRow, rep,
           Style(app.repeat == kRepeatOff ? theme::textFaint : theme::accent, theme::panel,
                 true));
    mx += static_cast<int>(rep.size()) + 2;
    std::wstring sh = app.shuffle ? L"SHUFFLE ON" : L"SHUFFLE OFF";
    if (mx + static_cast<int>(sh.size()) < b.x + b.w - 2) {
        c.text(mx, g.modeRow, sh,
               Style(app.shuffle ? theme::accent2 : theme::textFaint, theme::panel, true));
        mx += static_cast<int>(sh.size()) + 2;
    }
    if (app.segmentActive) {
        std::wstring seg = L"LOOP " + formatTime(app.segmentStart) + L"-" +
                           formatTime(app.segmentEnd);
        if (mx + static_cast<int>(seg.size()) < b.x + b.w - 2)
            c.text(mx, g.modeRow, seg, Style(theme::accent2, theme::panel, true));
    }
}

void drawUpNext(Canvas& c, const App& app, const NowGeometry& g, const Rect& b, int row) {
    if (row < 0) return;
    const Track* cur = app.currentTrack();
    if (!cur) return;

    int labelX = g.ix + 1;
    c.text(labelX, row, L"UP NEXT", Style(theme::textFaint, theme::panel, true));
    int x = labelX + 8;
    int avail = b.x + b.w - 3 - x;
    if (avail < 6) return;

    std::wstring text;
    Style st(theme::textDim, theme::panel);
    if (app.shuffle) {
        text = L"shuffle " + std::wstring(1, glyph::DOT) + L" next is random";
    } else if (app.repeat == kRepeatOne) {
        text = L"repeat one " + std::wstring(1, glyph::DOT) + L" looping this track";
        st = Style(theme::accent2, theme::panel);
    } else {
        int next = app.current + 1;
        if (next >= static_cast<int>(app.tracks.size())) {
            if (app.repeat == kRepeatAll)
                next = 0;
            else
                next = -1;
        }
        if (next >= 0) {
            const Track& t = app.tracks[static_cast<size_t>(next)];
            text = t.displayTitle() + L" " + std::wstring(1, glyph::DOT) + L" " +
                   t.displayArtist();
        } else {
            text = L"end of playlist";
            st = Style(theme::accent2, theme::panel);
        }
    }
    c.text(x, row, elide(text, avail), st);
}

void drawNowPlaying(Canvas& c, const App& app) {
    const Rect& b = app.layout.now;
    if (!b.valid()) return;

    c.fill(b.x + 1, b.y + 1, b.w - 2, b.h - 2, L' ', Style(theme::text, theme::panel));

    const Track* t = app.currentTrack();
    std::wstring upperExt;
    if (t) {
        upperExt = t->ext;
        for (size_t i = 0; i < upperExt.size(); ++i)
            upperExt[i] = static_cast<wchar_t>(towupper(static_cast<wint_t>(upperExt[i])));
    }

    c.box(b.x, b.y, b.w, b.h, Style(theme::border, theme::bg), L"NOW PLAYING",
          Style(theme::textDim, theme::bg, true), upperExt, Style(theme::accent2, theme::bg, true));

    NowGeometry g = nowGeometry(b);
    if (g.iw < 10) return;

    bool playing = app.audio.isPlaying();
    bool paused = app.audio.isPaused();
    std::wstring state;
    uint32_t fg = theme::textDim;
    uint32_t bg = kPillStoppedBg;
    if (playing) {
        state = L"\u25B6 PLAYING ";
        fg = theme::accent;
        bg = kPillPlayingBg;
    } else if (paused) {
        state = L"\u2016 PAUSED ";
        fg = theme::accent2;
        bg = kPillPausedBg;
    } else {
        state = L"\u25A0 STOPPED ";
        fg = theme::textDim;
        bg = kPillStoppedBg;
    }
    c.text(g.ix + 1, g.badgeRow, state, Style(fg, bg, true));

    if (g.compact) {
        std::wstring times = app.audio.isLoaded()
                                 ? formatTime(app.audio.position()) + L" / " +
                                       formatTime(app.audio.duration())
                                 : L"--:-- / --:--";
        if (g.iw > static_cast<int>(times.size()) + 16)
            c.textRight(b.x + b.w - 3, g.badgeRow, times,
                        Style(theme::textDim, theme::panel));
    }

    if (!t) {
        std::wstring hint = L"Select a track and press ENTER";
        int hx = g.ix + 1;
        int hy = g.titleRow;
        if (hy < b.y + b.h - 2)
            c.text(hx, hy, elide(hint, g.iw - 2), Style(theme::textFaint, theme::panel));
        int hy2 = g.compact ? g.miniRow : g.artistRow;
        if (hy2 >= 0 && hy2 < b.y + b.h - 1)
            c.text(hx, hy2, elide(L"SPACE play   / filter   ? help", g.iw - 2),
                   Style(theme::textFaint, theme::panel));
        if (g.visBottom >= g.visTop) drawSpectrum(c, app, g.ix, g.visTop, g.iw, g.visBottom - g.visTop + 1);
        int barRow = g.barRow;
        if (barRow >= b.y && barRow < b.y + b.h - 1)
            drawProgress(c, app, b, barRow, g.timesRow);
        drawModes(c, app, g, b);
        return;
    }

    // Track position on the right of the badge row.
    if (!g.compact) {
        std::wstring pos = intToW(static_cast<long long>(app.current + 1)) + L" / " +
                           intToW(static_cast<long long>(app.tracks.size()));
        if (g.iw > static_cast<int>(pos.size()) + 20)
            c.textRight(b.x + b.w - 3, g.badgeRow, pos,
                        Style(theme::textFaint, theme::panel));
    }

    int titleLines = g.compact ? 1 : (g.ih >= 19 ? 2 : 1);
    int titleW = g.iw - 2;
    std::vector<std::wstring> lines = wrapText(t->displayTitle(), titleW, titleLines);
    for (size_t i = 0; i < lines.size(); ++i)
        c.text(g.ix + 1, g.titleRow + static_cast<int>(i), lines[i],
               Style(theme::text, theme::panel, true));

    int artistY = g.compact ? g.artistRow : g.titleRow + static_cast<int>(lines.size());
    if (artistY >= 0 && artistY < b.y + b.h - 2) {
        std::wstring subtitle = t->displayArtist();
        if (g.compact) {
            if (!t->album.empty()) subtitle = joinNonEmpty(subtitle, t->album);
        } else if (!t->album.empty()) {
            subtitle = joinNonEmpty(subtitle, t->album);
        }
        c.text(g.ix + 1, artistY, elide(subtitle, g.iw - 2),
               Style(theme::textDim, theme::panel));
    }
    // Year and listening history share the line under artist/album.
    std::wstring extra = t->year;
    std::wstring listening;
    if (t->listened >= 1.0) {
        listening = L"LISTENED " + formatTime(t->listened);
        if (t->playCount > 0)
            listening += L" " + std::wstring(1, glyph::DOT) + L" " + intToW(t->playCount) +
                         (t->playCount == 1 ? L" PLAY" : L" PLAYS");
    } else if (t->playCount > 0) {
        listening = intToW(t->playCount) + (t->playCount == 1 ? L" PLAY" : L" PLAYS");
    } else {
        listening = L"NOT PLAYED YET";
    }
    extra = joinNonEmpty(extra, listening);
    bool extraShown = !g.compact && !extra.empty() && artistY >= 0 && artistY + 1 < g.visTop;
    if (extraShown)
        c.text(g.ix + 1, artistY + 1, elide(extra, g.iw - 2),
               Style(theme::textFaint, theme::panel));

    int upNextY = -1;
    if (g.upNextRow >= 0) {
        int metaEnd = artistY >= 0 ? artistY : g.titleRow;
        if (extraShown) metaEnd = artistY + 1;
        upNextY = metaEnd + 2;
        if (upNextY > g.upNextRow) upNextY = g.upNextRow;
    }
    drawUpNext(c, app, g, b, upNextY);

    int visTop = g.visTop;
    if (upNextY >= 0 && upNextY + 2 > visTop) visTop = upNextY + 2;

    if (g.miniRow >= 0) drawMiniSpectrum(c, app, g.ix + 1, g.miniRow, g.iw - 2);

    if (g.visBottom >= visTop && g.visBottom < b.y + b.h - 1)
        drawSpectrum(c, app, g.ix + 1, visTop, g.iw - 2, g.visBottom - visTop + 1);

    if (g.barRow >= 0 && g.barRow < b.y + b.h - 1)
        drawProgress(c, app, b, g.barRow, g.timesRow);

    drawModes(c, app, g, b);
}

void drawStatusBar(Canvas& c, const App& app) {
    const Layout& L = app.layout;
    int y = L.statusRow;
    int w = c.width();
    if (y < 0 || y >= c.height()) return;

    Style bg(theme::text, theme::panelAlt);
    c.fill(0, y, w, 1, L' ', bg);

    std::wstring state;
    uint32_t col = theme::textDim;
    if (app.audio.isPlaying()) {
        state = L"\u25B6 PLAYING";
        col = theme::accent;
    } else if (app.audio.isPaused()) {
        state = L"\u2016 PAUSED";
        col = theme::accent2;
    } else {
        state = L"\u25A0 STOPPED";
        col = theme::textDim;
    }
    c.text(1, y, state, Style(col, theme::panelAlt, true));

    int x = 15;
    if (w >= 52) {
        c.text(x, y, L"VOL", Style(theme::textFaint, theme::panelAlt, true));
        x += 4;
        int gaugeW = 10;
        int filled = static_cast<int>(app.volume * gaugeW + 0.5f);
        for (int i = 0; i < gaugeW; ++i) {
            bool on = i < filled && !app.muted;
            c.set(x + i, y, on ? glyph::BLOCK : glyph::SHADE,
                  Style(on ? theme::accent : theme::border, theme::panelAlt));
        }
        x += gaugeW + 1;
        int pct = static_cast<int>(app.volume * 100.0f + 0.5f);
        std::wstring label = app.muted ? L"MUTE" : padLeft(intToW(pct) + L"%", 4);
        c.text(x, y, label, Style(theme::textDim, theme::panelAlt));
        x += 5;
    }

    int rightEdge = w - 2;
    if (w >= 60) {
        std::wstring clock = app.clockText();
        c.textRight(rightEdge, y, clock, Style(theme::text, theme::panelAlt, true));
        rightEdge -= static_cast<int>(clock.size()) + 2;
    }

    if (app.timerActive()) {
        double left = app.limitRemaining();
        std::wstring label = L"LIMIT " + formatCountdown(left);
        int need = static_cast<int>(label.size());
        if (x + need + 2 < rightEdge) {
            uint32_t timerCol = left <= 60.0
                                    ? theme::danger
                                    : (left <= 300.0 ? theme::accent2 : theme::textDim);
            c.text(x, y, label, Style(timerCol, theme::panelAlt, true));
            x += need + 2;
        }
    }

    if (app.download.busy()) {
        static const wchar_t kSpin[4] = {L'|', L'/', L'-', L'\\'};
        int frame = static_cast<int>(app.download.elapsed() * 8.0) & 3;
        std::wstring text = std::wstring(1, kSpin[frame]) + L" DOWNLOADING " +
                            intToW(static_cast<long long>(app.download.elapsed())) + L"s";
        int avail = rightEdge - x;
        if (avail > 8) {
            text = elide(text, avail);
            c.text(rightEdge - static_cast<int>(text.size()) + 1, y, text,
                   Style(theme::accent2, theme::panelAlt, true));
        }
    } else if (app.statusVisible()) {
        int avail = rightEdge - x;
        if (avail > 4) {
            std::wstring text = elide(app.status, avail);
            c.text(rightEdge - static_cast<int>(text.size()) + 1, y, text,
                   Style(theme::accent2, theme::panelAlt, true));
        }
    } else if (w >= 100) {
        std::wstring right = intToW(static_cast<long long>(app.tracks.size())) + L" TRACKS";
        c.textRight(rightEdge, y, right, Style(theme::textFaint, theme::panelAlt));
        std::wstring modes = repeatLabel(app.repeat);
        if (app.shuffle) modes += L"  SHUFFLE";
        int mx = rightEdge - static_cast<int>(right.size()) - 4 - static_cast<int>(modes.size());
        if (mx > x + 4) c.text(mx, y, modes, Style(theme::textFaint, theme::panelAlt));
    }
}

void drawFooter(Canvas& c, const App& app) {
    int y = c.height() - 1;
    if (y <= app.layout.statusRow) return;
    c.fill(0, y, c.width(), 1, L' ', Style(theme::text, theme::bg));
    if (app.confirmDelete) {
        drawHints(c, y, kDeleteHints, sizeof(kDeleteHints) / sizeof(kDeleteHints[0]), 1,
                  c.width() - 1);
    } else if (app.renaming) {
        drawHints(c, y, kRenameHints, sizeof(kRenameHints) / sizeof(kRenameHints[0]), 1,
                  c.width() - 1);
    } else if (app.enteringSegment) {
        drawHints(c, y, kSegmentHints, sizeof(kSegmentHints) / sizeof(kSegmentHints[0]), 1,
                  c.width() - 1);
    } else if (app.enteringUrl) {
        drawHints(c, y, kUrlHints, sizeof(kUrlHints) / sizeof(kUrlHints[0]), 1,
                  c.width() - 1);
    } else if (app.searching || !app.query.empty()) {
        drawHints(c, y, kSearchHints, sizeof(kSearchHints) / sizeof(kSearchHints[0]), 1,
                  c.width() - 1);
    } else if (app.download.busy()) {
        drawHints(c, y, kDownloadHints, sizeof(kDownloadHints) / sizeof(kDownloadHints[0]), 1,
                  c.width() - 1);
    } else {
        drawHints(c, y, kHints, sizeof(kHints) / sizeof(kHints[0]), 1, c.width() - 1);
    }
}

void drawDeleteConfirm(Canvas& c, const App& app) {
    c.dim(0, 0, c.width(), c.height(), 0.82);

    int bw = c.width() - 8;
    if (bw > 74) bw = 74;
    if (bw < 40) bw = c.width() - 2;
    int bh = 10;
    if (bh > c.height() - 2) bh = c.height() - 2;
    if (bh < 6) return;
    int bx = (c.width() - bw) / 2;
    int by = (c.height() - bh) / 2;
    if (bx < 0) bx = 0;
    if (by < 0) by = 0;

    c.fill(bx + 1, by + 1, bw - 2, bh - 2, L' ', Style(theme::text, theme::panel));
    c.box(bx, by, bw, bh, Style(theme::danger, theme::bg), L"DELETE TRACK",
          Style(theme::danger, theme::bg, true), L"PERMANENT",
          Style(theme::textFaint, theme::bg));

    const Track* t = app.deleteTarget();
    std::wstring title = t ? t->displayTitle() : L"selected track";
    c.text(bx + 3, by + 2, elide(L"Delete \"" + title + L"\"?", bw - 6),
           Style(theme::text, theme::panel, true));

    if (bh >= 10 && t) {
        std::wstring sub = t->displayArtist();
        if (!t->album.empty()) sub = joinNonEmpty(sub, t->album);
        c.text(bx + 3, by + 3, elide(sub, bw - 6),
               Style(theme::textDim, theme::panel));
        c.text(bx + 3, by + 5, elide(t->path, bw - 6),
               Style(theme::textFaint, theme::panel));
        c.text(bx + 3, by + 7, L"This permanently deletes the file.",
               Style(theme::danger, theme::panel));
        c.text(bx + 3, by + 8, L"Y delete    N / ESC cancel",
               Style(theme::accent, theme::panel, true));
    } else {
        c.text(bx + 3, by + bh - 2, L"Y delete    N / ESC cancel",
               Style(theme::accent, theme::panel, true));
    }
}

void drawKeyLine(Canvas& c, int x, int y, const wchar_t* key, const wchar_t* desc, int keyW) {
    c.text(x, y, padRight(key, keyW), Style(theme::accent, theme::panel, true));
    c.text(x + keyW + 1, y, desc, Style(theme::textDim, theme::panel));
}

void drawHelp(Canvas& c, const App& app) {
    c.dim(0, 0, c.width(), c.height(), 0.82);

    int bw = c.width() - 8;
    if (bw > 78) bw = 78;
    if (bw < 40) bw = c.width() - 2;
    int bh = c.height() - 4;
    if (bh > 18) bh = 18;
    if (bh < 12) bh = c.height() - 2;
    int bx = (c.width() - bw) / 2;
    int by = (c.height() - bh) / 2;
    if (bx < 0) bx = 0;
    if (by < 0) by = 0;

    c.fill(bx + 1, by + 1, bw - 2, bh - 2, L' ', Style(theme::text, theme::panel));
    c.box(bx, by, bw, bh, Style(theme::borderHi, theme::bg), L"KEYBOARD & MOUSE",
          Style(theme::accent, theme::bg, true), L"? close", Style(theme::textFaint, theme::bg));

    int colW = (bw - 6) / 2;
    int lx = bx + 3;
    int rx = lx + colW + 2;
    int y = by + 2;

    if (bh >= 16) {
        c.text(lx, y, L"TRANSPORT", Style(theme::accent2, theme::panel, true));
        c.text(rx, y, L"MODE", Style(theme::accent2, theme::panel, true));
        ++y;
        drawKeyLine(c, lx, y, L"SPACE", L"play / pause", 9);
        drawKeyLine(c, rx, y, L"S", L"shuffle", 9);
        ++y;
        drawKeyLine(c, lx, y, L"ENTER", L"play selection", 9);
        drawKeyLine(c, rx, y, L"R", L"repeat off/all/one", 9);
        ++y;
        drawKeyLine(c, lx, y, L"N / P", L"next / previous", 9);
        drawKeyLine(c, rx, y, L"T", L"sort (shift reverse)", 9);
        ++y;
        drawKeyLine(c, lx, y, L"\u2190 / \u2192", L"seek 5s (shift 30s)", 9);
        drawKeyLine(c, rx, y, L"+ / -", L"volume", 9);
        y += 2;
        c.text(lx, y, L"LIBRARY", Style(theme::accent2, theme::panel, true));
        c.text(rx, y, L"MOUSE", Style(theme::accent2, theme::panel, true));
        ++y;
        drawKeyLine(c, lx, y, L"\u2191 / \u2193", L"select track", 9);
        drawKeyLine(c, rx, y, L"CLICK", L"select track", 9);
        ++y;
        drawKeyLine(c, lx, y, L"/", L"filter library", 9);
        drawKeyLine(c, rx, y, L"2X", L"play track", 9);
        ++y;
        drawKeyLine(c, lx, y, L"B / F5", L"playlists / rescan", 9);
        drawKeyLine(c, rx, y, L"BAR", L"seek", 9);
        ++y;
        drawKeyLine(c, lx, y, L"dd / re", L"delete / rename", 9);
        drawKeyLine(c, rx, y, L"WHEEL", L"scroll list", 9);
        ++y;
        drawKeyLine(c, lx, y, L"Q", L"quit", 9);
        drawKeyLine(c, rx, y, L"U", L"YouTube / Spotify", 9);
        if (bh >= 18) drawKeyLine(c, lx, y + 1, L"C / X", L"segment / clear", 9);
    } else {
        drawKeyLine(c, lx, y, L"SPACE", L"play / pause", 9);
        ++y;
        drawKeyLine(c, lx, y, L"ENTER", L"play selection", 9);
        ++y;
        drawKeyLine(c, lx, y, L"/", L"filter", 9);
        ++y;
        drawKeyLine(c, lx, y, L"U", L"download URL", 9);
        ++y;
        drawKeyLine(c, lx, y, L"Q", L"quit", 9);
    }

    if (bh < 18 && by + bh - 2 > y) {
        std::wstring tip = L"music library: " + app.folder;
        c.text(lx, by + bh - 2, elide(tip, bw - 6), Style(theme::textFaint, theme::panel));
    }
}

}  // namespace

void computeLayout(Layout& L, int cols, int rows, bool showSearch) {
    L = Layout();
    L.cols = cols;
    L.rows = rows;
    L.contentTop = 1;
    L.statusRow = rows - 2;
    L.contentBottom = rows - 3;
    if (cols < 44 || rows < 10) return;

    int contentH = L.contentBottom - L.contentTop + 1;
    if (contentH < 3) return;

    L.wide = (cols >= 104 && contentH >= 18);
    if (L.wide) {
        int leftW = cols * 56 / 100;
        if (leftW < 56) leftW = 56;
        if (leftW > cols - 40) leftW = cols - 40;
        if (leftW < 40) leftW = cols / 2;
        L.playlist = Rect(0, L.contentTop, leftW, contentH);
        L.now = Rect(leftW + 1, L.contentTop, cols - leftW - 1, contentH);
    } else {
        int nowH = 0;
        if (contentH >= 13) {
            nowH = contentH / 3;
            if (nowH < 7) nowH = 7;
            if (nowH > 12) nowH = 12;
            if (contentH - nowH < 5) nowH = 0;
        }
        int pH = contentH - nowH;
        L.playlist = Rect(0, L.contentTop, cols, pH);
        if (nowH > 0) L.now = Rect(0, L.contentTop + pH, cols, nowH);
    }

    int innerX = L.playlist.x + 1;
    int innerY = L.playlist.y + 1;
    int innerH = L.playlist.h - 2;
    if (showSearch && innerH > 2) {
        L.searchRow = innerY;
        ++innerY;
        --innerH;
    }
    L.list = Rect(innerX, innerY, L.playlist.w - 2, innerH);
    L.listFirstRow = innerY;
    L.listRows = innerH;

    if (L.now.valid()) {
        NowGeometry g = nowGeometry(L.now);
        L.progress = Rect(L.now.x + 2, g.barRow, L.now.w - 4, 1);
    }
    if (cols >= 52) L.volume = Rect(19, L.statusRow, 10, 1);
}

void renderApp(Canvas& canvas, const App& app) {
    canvas.clear(Style(theme::text, theme::bg));
    if (canvas.width() < 44 || canvas.height() < 10) {
        drawTooSmall(canvas);
        return;
    }
    drawHeader(canvas, app);
    drawPlaylist(canvas, app);
    if (app.layout.now.valid()) drawNowPlaying(canvas, app);
    drawStatusBar(canvas, app);
    drawFooter(canvas, app);
    if (app.confirmDelete) drawDeleteConfirm(canvas, app);
    if (app.showHelp) drawHelp(canvas, app);
}

}  // namespace mt







