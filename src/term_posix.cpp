// term_posix.cpp - Linux/Unix terminal backend: raw input, ANSI output, SGR mouse.
#include "term.h"

#include <cerrno>
#include <climits>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

#ifndef _WIN32

namespace mt {

namespace {

struct termios g_savedTermios;
bool g_haveSavedTermios = false;

void restoreOnSignal(int sig) {
    static const char kRestore[] =
        "\x1b[0m\x1b[?25h\x1b[?1006l\x1b[?1000l\x1b[?1049l";
    ssize_t ignored = ::write(STDOUT_FILENO, kRestore, sizeof(kRestore) - 1);
    (void)ignored;
    if (g_haveSavedTermios) ::tcsetattr(STDIN_FILENO, TCSAFLUSH, &g_savedTermios);
    ::_exit(128 + sig);
}

bool decodeUtf8Char(const std::string& s, size_t pos, wchar_t* out, size_t* len) {
    unsigned char c = static_cast<unsigned char>(s[pos]);
    uint32_t cp = 0;
    int n = 0;
    if (c < 0x80) {
        cp = c;
        n = 1;
    } else if ((c & 0xE0) == 0xC0) {
        cp = c & 0x1F;
        n = 2;
    } else if ((c & 0xF0) == 0xE0) {
        cp = c & 0x0F;
        n = 3;
    } else if ((c & 0xF8) == 0xF0) {
        cp = c & 0x07;
        n = 4;
    } else {
        *out = static_cast<wchar_t>(0xFFFD);
        *len = 1;
        return true;
    }

    if (pos + static_cast<size_t>(n) > s.size()) return false;
    for (int k = 1; k < n; ++k) {
        unsigned char cc = static_cast<unsigned char>(s[pos + static_cast<size_t>(k)]);
        if ((cc & 0xC0) != 0x80) {
            *out = static_cast<wchar_t>(0xFFFD);
            *len = 1;
            return true;
        }
        cp = (cp << 6) | (cc & 0x3F);
    }
    if ((n == 2 && cp < 0x80) || (n == 3 && cp < 0x800) || (n == 4 && cp < 0x10000) ||
        cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
        cp = 0xFFFD;
    *out = static_cast<wchar_t>(cp);
    *len = static_cast<size_t>(n);
    return true;
}

std::vector<int> parseParams(const std::string& params) {
    std::vector<int> out;
    int current = 0;
    bool have = false;
    for (size_t i = 0; i < params.size(); ++i) {
        char c = params[i];
        if (c == ';') {
            out.push_back(have ? current : 0);
            current = 0;
            have = false;
        } else if (c >= '0' && c <= '9') {
            current = current * 10 + (c - '0');
            have = true;
        }
    }
    out.push_back(have ? current : 0);
    return out;
}

void addKey(std::vector<InputEvent>& out, int key, wchar_t ch, bool ctrl, bool alt, bool shift) {
    InputEvent ev;
    ev.type = InputEvent::Key;
    ev.key = key;
    ev.ch = ch;
    ev.ctrl = ctrl;
    ev.alt = alt;
    ev.shift = shift;
    out.push_back(ev);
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
      outFd_(STDOUT_FILENO),
      inFd_(STDIN_FILENO),
      savedFlags_(0),
      raw_(false),
      escPending_(false),
      haveLastClick_(false),
      lastClickX_(0),
      lastClickY_(0) {
    std::memset(&savedTermios_, 0, sizeof(savedTermios_));
}

Terminal::~Terminal() { shutdown(); }

bool Terminal::init(bool color) {
    color_ = color;
    inFd_ = STDIN_FILENO;
    outFd_ = STDOUT_FILENO;
    if (!::isatty(inFd_) || !::isatty(outFd_)) return false;
    if (::tcgetattr(inFd_, &savedTermios_) != 0) return false;

    struct termios raw = savedTermios_;
    ::cfmakeraw(&raw);
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;
    if (::tcsetattr(inFd_, TCSAFLUSH, &raw) != 0) return false;
    raw_ = true;

    savedFlags_ = ::fcntl(inFd_, F_GETFL, 0);
    if (savedFlags_ >= 0) ::fcntl(inFd_, F_SETFL, savedFlags_ | O_NONBLOCK);

    g_savedTermios = savedTermios_;
    g_haveSavedTermios = true;

    std::signal(SIGTERM, restoreOnSignal);
    std::signal(SIGHUP, restoreOnSignal);
    std::signal(SIGINT, restoreOnSignal);

    inited_ = true;
    alive_ = true;
    forceClear_ = true;
    cols_ = 80;
    rows_ = 24;
    updateSize(NULL);

    writeRaw(L"\x1b[?1049h\x1b[?25l\x1b[?1000h\x1b[?1006h\x1b[2J\x1b[H");
    return true;
}

void Terminal::restore() {
    if (!inited_) return;
    writeRaw(L"\x1b[0m\x1b[?25h\x1b[?1006l\x1b[?1000l\x1b[?1049l");
    if (raw_) {
        ::tcsetattr(inFd_, TCSAFLUSH, &savedTermios_);
        if (savedFlags_ >= 0) ::fcntl(inFd_, F_SETFL, savedFlags_);
        raw_ = false;
    }
    g_haveSavedTermios = false;
    std::signal(SIGTERM, SIG_DFL);
    std::signal(SIGHUP, SIG_DFL);
    std::signal(SIGINT, SIG_DFL);
    inited_ = false;
    alive_ = false;
}

void Terminal::shutdown() {
    if (!inited_) return;
    restore();
}

void Terminal::setTitle(const std::wstring& title) {
    if (!alive_) return;
    writeRaw(L"\x1b]2;" + title + L"\x07");
}

void Terminal::invalidate() { forceClear_ = true; }

void Terminal::writeRaw(const std::wstring& s) {
    if (s.empty() || outFd_ < 0) return;
    std::string data = wideToUtf8(s);
    size_t off = 0;
    int stalls = 0;
    while (off < data.size()) {
        ssize_t n = ::write(outFd_, data.data() + off, data.size() - off);
        if (n > 0) {
            off += static_cast<size_t>(n);
            stalls = 0;
            continue;
        }
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            struct pollfd pfd;
            pfd.fd = outFd_;
            pfd.events = POLLOUT;
            pfd.revents = 0;
            int pr = ::poll(&pfd, 1, 100);
            if (pr > 0) continue;
            if (pr < 0 && errno == EINTR) continue;
            if (++stalls > 50) {  // five seconds without draining
                alive_ = false;
                break;
            }
            continue;
        }
        alive_ = false;
        break;
    }
}

void Terminal::updateSize(bool* changed) {
    if (changed) *changed = false;
    struct winsize ws;
    if (::ioctl(outFd_, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0 && ws.ws_row > 0) {
        if (static_cast<int>(ws.ws_col) != cols_ || static_cast<int>(ws.ws_row) != rows_) {
            cols_ = static_cast<int>(ws.ws_col);
            rows_ = static_cast<int>(ws.ws_row);
            if (changed) *changed = true;
            forceClear_ = true;
        }
    }
    originX_ = 0;
    originY_ = 0;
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

    char buf[4096];
    for (;;) {
        ssize_t n = ::read(inFd_, buf, sizeof(buf));
        if (n > 0) {
            inputBuf_.append(buf, static_cast<size_t>(n));
            if (inputBuf_.size() > 1024 * 1024) inputBuf_.erase(0, inputBuf_.size() - 65536);
            continue;
        }
        if (n == 0) {
            alive_ = false;
            return;
        }
        if (errno == EINTR) continue;
        if (errno == EAGAIN || errno == EWOULDBLOCK) break;
        alive_ = false;
        return;
    }

    parseInput(out);
}

void Terminal::parseInput(std::vector<InputEvent>& out) {
    size_t pos = 0;
    Clock::time_point now = Clock::now();

    while (pos < inputBuf_.size()) {
        unsigned char b = static_cast<unsigned char>(inputBuf_[pos]);

        if (b == 0x1b) {
            if (pos + 1 >= inputBuf_.size()) {
                // A lone ESC may still be the prefix of a sequence. Give it a
                // frame to complete, then treat it as the Escape key.
                if (escPending_ &&
                    std::chrono::duration<double>(now - escAt_).count() > 0.04) {
                    addKey(out, VK_ESCAPE, 0, false, false, false);
                    escPending_ = false;
                    ++pos;
                    continue;
                }
                if (!escPending_) {
                    escPending_ = true;
                    escAt_ = now;
                }
                break;
            }

            char next = inputBuf_[pos + 1];
            if (next == '[') {
                size_t end = pos + 2;
                while (end < inputBuf_.size()) {
                    unsigned char c = static_cast<unsigned char>(inputBuf_[end]);
                    if (c >= 0x40 && c <= 0x7E) break;
                    ++end;
                }
                if (end >= inputBuf_.size()) break;  // incomplete CSI

                char final = inputBuf_[end];
                std::string params = inputBuf_.substr(pos + 2, end - (pos + 2));
                escPending_ = false;

                if (final == 'M' || final == 'm') {
                    if (!params.empty() && params[0] == '<') {
                        std::vector<int> nums = parseParams(params.substr(1));
                        if (nums.size() >= 3) {
                            int cb = nums[0];
                            int mx = nums[1] - 1;
                            int my = nums[2] - 1;
                            if (mx < 0) mx = 0;
                            if (my < 0) my = 0;
                            bool shift = (cb & 4) != 0;
                            bool alt = (cb & 8) != 0;
                            bool ctrl = (cb & 16) != 0;

                            if (cb & 64) {
                                InputEvent ev;
                                ev.type = InputEvent::Mouse;
                                ev.mx = mx;
                                ev.my = my;
                                ev.wheel = ((cb & 1) == 0) ? 1 : -1;
                                ev.shift = shift;
                                ev.alt = alt;
                                ev.ctrl = ctrl;
                                out.push_back(ev);
                            } else if (final == 'M') {
                                int low = cb & 3;
                                int button = low == 0 ? 1 : (low == 1 ? 3 : (low == 2 ? 2 : 0));
                                if (button) {
                                    bool dbl = false;
                                    if (button == 1) {
                                        Clock::time_point clickNow = Clock::now();
                                        dbl = haveLastClick_ &&
                                              std::chrono::duration<double>(clickNow -
                                                                            lastClickAt_)
                                                      .count() < 0.4 &&
                                              std::abs(mx - lastClickX_) <= 1 &&
                                              std::abs(my - lastClickY_) <= 1;
                                        if (dbl) {
                                            haveLastClick_ = false;
                                        } else {
                                            haveLastClick_ = true;
                                            lastClickAt_ = clickNow;
                                            lastClickX_ = mx;
                                            lastClickY_ = my;
                                        }
                                    }
                                    InputEvent ev;
                                    ev.type = InputEvent::Mouse;
                                    ev.mx = mx;
                                    ev.my = my;
                                    ev.button = button;
                                    ev.doubleClick = dbl;
                                    ev.shift = shift;
                                    ev.alt = alt;
                                    ev.ctrl = ctrl;
                                    out.push_back(ev);
                                } else if (button == 0 && final == 'M') {
                                    // Button 0 with the motion bit is a drag.
                                }
                            }
                        }
                    }
                    pos = end + 1;
                    continue;
                }

                std::vector<int> nums = parseParams(params);
                int mod = (nums.size() >= 2 && nums[1] > 0) ? nums[1] : 1;
                int m = mod - 1;
                bool shift = (m & 1) != 0;
                bool alt = (m & 2) != 0;
                bool ctrl = (m & 4) != 0;

                int vk = 0;
                if (final == 'A')
                    vk = VK_UP;
                else if (final == 'B')
                    vk = VK_DOWN;
                else if (final == 'C')
                    vk = VK_RIGHT;
                else if (final == 'D')
                    vk = VK_LEFT;
                else if (final == 'H')
                    vk = VK_HOME;
                else if (final == 'F')
                    vk = VK_END;
                else if (final == 'Z') {
                    vk = VK_TAB;
                    shift = true;
                } else if (final == '~') {
                    int code = nums.empty() ? 0 : nums[0];
                    switch (code) {
                        case 1:
                            vk = VK_HOME;
                            break;
                        case 3:
                            vk = VK_DELETE;
                            break;
                        case 4:
                            vk = VK_END;
                            break;
                        case 5:
                            vk = VK_PRIOR;
                            break;
                        case 6:
                            vk = VK_NEXT;
                            break;
                        case 11:
                            vk = VK_F1;
                            break;
                        case 12:
                            vk = VK_F2;
                            break;
                        case 13:
                            vk = VK_F3;
                            break;
                        case 14:
                            vk = VK_F4;
                            break;
                        case 15:
                            vk = VK_F5;
                            break;
                        default:
                            break;
                    }
                }
                if (vk) addKey(out, vk, 0, ctrl, alt, shift);
                pos = end + 1;
                continue;
            }

            if (next == 'O') {
                if (pos + 2 >= inputBuf_.size()) break;  // incomplete SS3
                char c = inputBuf_[pos + 2];
                escPending_ = false;
                int vk = 0;
                if (c == 'A')
                    vk = VK_UP;
                else if (c == 'B')
                    vk = VK_DOWN;
                else if (c == 'C')
                    vk = VK_RIGHT;
                else if (c == 'D')
                    vk = VK_LEFT;
                else if (c == 'H')
                    vk = VK_HOME;
                else if (c == 'F')
                    vk = VK_END;
                else if (c == 'P')
                    vk = VK_F1;
                else if (c == 'Q')
                    vk = VK_F2;
                else if (c == 'R')
                    vk = VK_F3;
                else if (c == 'S')
                    vk = VK_F4;
                if (vk) addKey(out, vk, 0, false, false, false);
                pos += 3;
                continue;
            }

            // ESC followed by an ordinary character: emit Escape and let the
            // next iteration handle the character.
            addKey(out, VK_ESCAPE, 0, false, false, false);
            escPending_ = false;
            ++pos;
            continue;
        }

        escPending_ = false;

        if (b == '\r' || b == '\n') {
            addKey(out, VK_RETURN, 0, false, false, false);
            ++pos;
            continue;
        }
        if (b == 0x7f || b == 0x08) {
            addKey(out, VK_BACK, 0, false, false, false);
            ++pos;
            continue;
        }
        if (b == 0x09) {
            addKey(out, VK_TAB, 0, false, false, false);
            ++pos;
            continue;
        }
        if (b >= 1 && b <= 26) {
            addKey(out, 'A' + b - 1, static_cast<wchar_t>(b), true, false, false);
            ++pos;
            continue;
        }
        if (b == 0) {
            ++pos;
            continue;
        }

        wchar_t ch = 0;
        size_t len = 0;
        if (!decodeUtf8Char(inputBuf_, pos, &ch, &len)) break;
        int vk = 0;
        if (ch < 128) {
            if (ch >= L'a' && ch <= L'z')
                vk = static_cast<int>(ch) - 32;
            else if (ch >= L'A' && ch <= L'Z')
                vk = static_cast<int>(ch);
            else
                vk = static_cast<int>(ch);
        }
        addKey(out, vk, ch, false, false, false);
        pos += len;
    }

    if (pos > 0) inputBuf_.erase(0, pos);
}

}  // namespace mt

#endif  // _WIN32
