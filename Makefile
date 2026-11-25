# MiniTune - terminal music player
# MinGW.org GCC 6.3 has no std::filesystem/threads, so this targets C++14 + Win32.
# Recipes use plain cmd.exe commands so mingw32-make works without sh/rm.
CXX ?= g++
CXXFLAGS ?= -std=c++14 -O2 -Wall -Wextra -Isrc -static-libgcc -static-libstdc++ -MMD -MP
LDLIBS = -lole32 -luuid -lwinmm -lksuser -lshlwapi -lshell32

SOURCES = src/main.cpp src/app.cpp src/ui.cpp src/audio.cpp src/fft.cpp \
          src/track.cpp src/term.cpp src/canvas.cpp
OBJECTS = $(SOURCES:src/%.cpp=build/obj/%.o) build/obj/miniaudio_impl.o
DEPS = $(OBJECTS:.o=.d)

all: build/minitune.exe

build:
	if not exist build mkdir build

build/obj: | build
	if not exist build\obj mkdir build\obj

build/obj/%.o: src/%.cpp | build/obj
	$(CXX) $(CXXFLAGS) -c $< -o $@

build/obj/miniaudio_impl.o: src/miniaudio_impl.cpp vendor/miniaudio.h | build/obj
	$(CXX) $(CXXFLAGS) -c $< -o $@

build/minitune.exe: $(OBJECTS)
	$(CXX) $(CXXFLAGS) $(OBJECTS) -o $@ $(LDLIBS)

build/make_demo.exe: tools/make_demo.cpp | build
	$(CXX) -std=c++14 -O2 $< -o $@

demo: build/make_demo.exe
	build/make_demo.exe music

clean:
	if exist build\obj rmdir /s /q build\obj
	if exist build\minitune.exe del /q build\minitune.exe

-include $(DEPS)

.PHONY: all demo clean

