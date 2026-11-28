#include "term.h"

#include <cstdio>

#ifdef _WIN32

namespace mt {

namespace {

Terminal* g_terminal = NULL;

BOOL WINAPI consoleCtrlHandler(DWORD type) {
    if (type == CTRL_C_EVENT) return TRUE;  // Ctrl+C arrives as a key press instead
    if (g_terminal) g_terminal->shutdown();
    return TRUE;
}

bool isModifierKey(WORD vk) {
    switch (vk) {
        case VK_SHIFT:
        case VK_LSHIFT:
        case VK_RSHIFT:
        case VK_CONTROL:
        case VK_LCONTROL:
        case VK_RCONTROL:
        case VK_MENU:
        case VK_LMENU:
        case VK_RMENU:
        case VK_CAPITAL:
        case VK_NUMLOCK:
        case VK_SCROLL:
        case VK_LWIN:
        case VK_RWIN:
        case VK_APPS:
            return true;
        default:
            return false;
    }
}

}  // namespace

Terminal::Terminal()
    : inited_(false),
      alive_(false),
      color_(true),
      cols_(80),
      rows_(24),
      originX_(0),
      originY_(0),
      forceClear_(true),
      out_(INVALID_HANDLE_VALUE),
      in_(INVALID_HANDLE_VALUE),
      savedOutMode_(0),
      savedInMode_(0),
      savedCP_(0),
      prevButtons_(0) {}

Terminal::~Terminal() { shutdown(); }

bool Terminal::init(bool color) {
    color_ = color;
    out_ = ::GetStdHandle(STD_OUTPUT_HANDLE);
    in_ = ::GetStdHandle(STD_INPUT_HANDLE);
    if (out_ == INVALID_HANDLE_VALUE || in_ == INVALID_HANDLE_VALUE) return false;
    if (!::GetConsoleMode(out_, &savedOutMode_)) return false;
    if (!::GetConsoleMode(in_, &savedInMode_)) return false;

    DWORD outMode = savedOutMode_ | ENABLE_PROCESSED_OUTPUT | ENABLE_VIRTUAL_TERMINAL_PROCESSING;
    if (!::SetConsoleMode(out_, outMode)) {
        // No VT support: the whole UI depends on ANSI escapes.
        return false;
    }

    DWORD inMode = (savedInMode_ | ENABLE_MOUSE_INPUT | ENABLE_EXTENDED_FLAGS |
                    ENABLE_WINDOW_INPUT) &
                   ~(ENABLE_QUICK_EDIT_MODE | ENABLE_PROCESSED_INPUT | ENABLE_LINE_INPUT |
                     ENABLE_ECHO_INPUT);
    ::SetConsoleMode(in_, inMode);

    savedCP_ = ::GetConsoleOutputCP();
    ::SetConsoleOutputCP(CP_UTF8);
    wchar_t title[512];
    DWORD titleLen = ::GetConsoleTitleW(title, 512);
    if (titleLen > 0 && titleLen < 512) savedTitle_.assign(title, titleLen);
    ::SetConsoleTitleW(L"MiniTune");

    inited_ = true;
    alive_ = true;
    g_terminal = this;
    ::SetConsoleCtrlHandler(consoleCtrlHandler, TRUE);

    bool changed = false;
    updateSize(&changed);
    forceClear_ = true;

    writeRaw(L"\x1b[?1049h");
    writeRaw(L"\x1b[2J\x1b[H\x1b[?25l");
    return true;
}

void Terminal::restore() {
    if (!inited_) return;
    writeRaw(L"\x1b[0m\x1b[?25h\x1b[?1049l");
    ::SetConsoleMode(out_, savedOutMode_);
    ::SetConsoleMode(in_, savedInMode_);
    if (savedCP_ != 0) ::SetConsoleOutputCP(savedCP_);
    if (!savedTitle_.empty()) ::SetConsoleTitleW(savedTitle_.c_str());
    inited_ = false;
    alive_ = false;
    g_terminal = NULL;
}

void Terminal::shutdown() {
    if (!inited_) return;
    ::SetConsoleCtrlHandler(consoleCtrlHandler, FALSE);
    restore();
}

void Terminal::setTitle(const std::wstring& title) {
    if (!alive_) return;
    ::SetConsoleTitleW(title.c_str());
}

void Terminal::invalidate() { forceClear_ = true; }

void Terminal::writeRaw(const std::wstring& s) {
    if (s.empty() || out_ == INVALID_HANDLE_VALUE) return;
    DWORD written = 0;
    ::WriteConsoleW(out_, s.c_str(), static_cast<DWORD>(s.size()), &written, NULL);
}

void Terminal::updateSize(bool* changed) {
    if (changed) *changed = false;
    CONSOLE_SCREEN_BUFFER_INFO bi;
    if (!::GetConsoleScreenBufferInfo(out_, &bi)) {
        alive_ = false;
        return;
    }
    int w = bi.srWindow.Right - bi.srWindow.Left + 1;
    int h = bi.srWindow.Bottom - bi.srWindow.Top + 1;
    if (w < 1) w = 1;
    if (h < 1) h = 1;

    if (w != cols_ || h != rows_) {
        cols_ = w;
        rows_ = h;
        if (changed) *changed = true;
        forceClear_ = true;
    }
    if (bi.srWindow.Left != originX_ || bi.srWindow.Top != originY_) {
        originX_ = bi.srWindow.Left;
        originY_ = bi.srWindow.Top;
        forceClear_ = true;
    }
}

void Terminal::present(const Canvas& canvas) {
    if (!alive_) return;

    bool changed = false;
    updateSize(&changed);

    int rows = rows_;
    if (prev_.size() != static_cast<size_t>(rows)) {
        prev_.assign(static_cast<size_t>(rows), std::wstring());
        forceClear_ = true;
    }

    cur_.resize(static_cast<size_t>(rows));
    int drawRows = canvas.height() < rows ? canvas.height() : rows;
    for (int y = 0; y < rows; ++y) {
        if (y < drawRows)
            cur_[static_cast<size_t>(y)] = canvas.rowAnsi(y);
        else
            cur_[static_cast<size_t>(y)] = std::wstring(static_cast<size_t>(cols_), L' ');
    }

    std::wstring out;
    if (forceClear_) {
        out += L"\x1b[2J\x1b[H";
        forceClear_ = false;
        for (int y = 0; y < rows; ++y) prev_[static_cast<size_t>(y)].clear();
    }

    for (int y = 0; y < rows; ++y) {
        if (cur_[static_cast<size_t>(y)] == prev_[static_cast<size_t>(y)]) continue;
        out += L"\x1b[";
        out += intToW(originY_ + y + 1);
        out += L";";
        out += intToW(originX_ + 1);
        out += L"H";
        out += cur_[static_cast<size_t>(y)];
    }
    if (!out.empty()) writeRaw(out);
    prev_ = cur_;
}

void Terminal::poll(std::vector<InputEvent>& out) {
    if (!alive_) return;

    bool changed = false;
    updateSize(&changed);
    if (changed) {
        InputEvent ev;
        ev.type = InputEvent::Resize;
        out.push_back(ev);
    }

    for (;;) {
        INPUT_RECORD recs[64];
        DWORD available = 0;
        if (!::PeekConsoleInputW(in_, recs, 64, &available)) {
            alive_ = false;
            return;
        }
        if (available == 0) return;

        DWORD count = 0;
        if (!::ReadConsoleInputW(in_, recs, 64, &count)) {
            alive_ = false;
            return;
        }
        if (count == 0) return;

        for (DWORD i = 0; i < count; ++i) {
            const INPUT_RECORD& r = recs[i];
            if (r.EventType == KEY_EVENT) {
                const KEY_EVENT_RECORD& k = r.Event.KeyEvent;
                if (!k.bKeyDown) continue;
                if (isModifierKey(k.wVirtualKeyCode)) continue;

                InputEvent ev;
                ev.type = InputEvent::Key;
                ev.key = static_cast<int>(k.wVirtualKeyCode);
                ev.ch = k.uChar.UnicodeChar;
                ev.ctrl = (k.dwControlKeyState & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)) != 0;
                ev.alt = (k.dwControlKeyState & (LEFT_ALT_PRESSED | RIGHT_ALT_PRESSED)) != 0;
                ev.shift = (k.dwControlKeyState & SHIFT_PRESSED) != 0;
                out.push_back(ev);
            } else if (r.EventType == MOUSE_EVENT) {
                const MOUSE_EVENT_RECORD& m = r.Event.MouseEvent;
                InputEvent ev;
                ev.type = InputEvent::Mouse;
                ev.mx = m.dwMousePosition.X - originX_;
                ev.my = m.dwMousePosition.Y - originY_;

                if (m.dwEventFlags & MOUSE_WHEELED) {
                    int delta = static_cast<short>(HIWORD(m.dwButtonState));
                    ev.wheel = delta / 120;
                    if (ev.wheel != 0) out.push_back(ev);
                } else {
                    DWORD buttons = m.dwButtonState;
                    DWORD pressed = buttons & ~prevButtons_;
                    prevButtons_ = buttons;
                    if (pressed & FROM_LEFT_1ST_BUTTON_PRESSED) {
                        ev.button = 1;
                        ev.doubleClick = (m.dwEventFlags & DOUBLE_CLICK) != 0;
                        out.push_back(ev);
                    } else if (pressed & RIGHTMOST_BUTTON_PRESSED) {
                        ev.button = 2;
                        ev.doubleClick = (m.dwEventFlags & DOUBLE_CLICK) != 0;
                        out.push_back(ev);
                    }
                }
            } else if (r.EventType == WINDOW_BUFFER_SIZE_EVENT) {
                InputEvent ev;
                ev.type = InputEvent::Resize;
                out.push_back(ev);
            }
        }
        if (count < 64) return;
    }
}

}  // namespace mt

#endif  // _WIN32

