// term.h - terminal control: raw input, VT output, diffed frames (Win32 + POSIX).
#pragma once

#include <string>
#include <vector>

#include "canvas.h"
#include "common.h"

#ifdef _WIN32
#ifndef ENABLE_VIRTUAL_TERMINAL_PROCESSING
#define ENABLE_VIRTUAL_TERMINAL_PROCESSING 0x0004
#endif
#else
#include <termios.h>
#endif

namespace mt {

struct InputEvent {
    enum Type { Key, Mouse, Resize };

    Type type;
    int key;
    wchar_t ch;
    bool ctrl;
    bool alt;
    bool shift;

    int mx;
    int my;
    int button;  // 1 = left, 2 = right, 3 = middle; 0 = none
    bool doubleClick;
    int wheel;   // notches, positive = up

    InputEvent()
        : type(Key), key(0), ch(0), ctrl(false), alt(false), shift(false), mx(0), my(0),
          button(0), doubleClick(false), wheel(0) {}
};

class Terminal {
public:
    Terminal();
    ~Terminal();

    bool init(bool color);
    void shutdown();

    bool alive() const { return alive_; }
    bool colorEnabled() const { return color_; }
    int cols() const { return cols_; }
    int rows() const { return rows_; }

    void present(const Canvas& canvas);
    void invalidate();
    void poll(std::vector<InputEvent>& out);
    void setTitle(const std::wstring& title);

private:
    bool inited_;
    bool alive_;
    bool color_;
    int cols_;
    int rows_;
    int originX_;
    int originY_;
    bool forceClear_;
    std::vector<std::wstring> prev_;
    std::vector<std::wstring> cur_;

#ifdef _WIN32
    HANDLE out_;
    HANDLE in_;
    DWORD savedOutMode_;
    DWORD savedInMode_;
    UINT savedCP_;
    std::wstring savedTitle_;
    DWORD prevButtons_;
#else
    int outFd_;
    int inFd_;
    struct termios savedTermios_;
    int savedFlags_;
    bool raw_;
    std::string inputBuf_;
    bool escPending_;
    Clock::time_point escAt_;
    bool haveLastClick_;
    Clock::time_point lastClickAt_;
    int lastClickX_;
    int lastClickY_;
    void parseInput(std::vector<InputEvent>& out);
#endif

    void updateSize(bool* changed);
    void writeRaw(const std::wstring& s);
    void restore();

    Terminal(const Terminal&);
    Terminal& operator=(const Terminal&);
};

}  // namespace mt

