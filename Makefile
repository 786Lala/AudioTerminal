# MiniTune - terminal music player
#
# Windows: MinGW (mingw32-make) builds build\minitune.exe. MinGW.org GCC 6.3 has
# no std::filesystem/threads, so the Windows path targets C++14 + Win32.
# Linux:   make builds build/minitune and links miniaudio against -ldl/-pthread.

ifeq ($(OS),Windows_NT)
    MKDIR_BUILD = if not exist build mkdir build
    MKDIR_OBJ   = if not exist build\obj mkdir build\obj
    RM_OBJ      = if exist build\obj rmdir /s /q build\obj
    RM_EXE      = if exist build\minitune.exe del /q build\minitune.exe
    RM_DEMO     = if exist build\make_demo.exe del /q build\make_demo.exe
    EXE         = build/minitune.exe
    DEMO_EXE    = build/make_demo.exe
    PLATFORM_SOURCES = src/term.cpp src/download.cpp src/platform.cpp
    LD_LIBS     = -lole32 -luuid -lwinmm -lksuser -lshlwapi -lshell32
    CXXFLAGS   ?= -std=c++14 -O2 -Wall -Wextra -Isrc -static-libgcc -static-libstdc++ -MMD -MP
else
    MKDIR_BUILD = mkdir -p build
    MKDIR_OBJ   = mkdir -p build/obj
    RM_OBJ      = rm -rf build/obj
    RM_EXE      = rm -f build/minitune
    RM_DEMO     = rm -f build/make_demo
    EXE         = build/minitune
    DEMO_EXE    = build/make_demo
    PLATFORM_SOURCES = src/term_posix.cpp src/download_posix.cpp src/platform.cpp
    LD_LIBS     = -ldl -pthread -lm
    CXXFLAGS   ?= -std=c++14 -O2 -Wall -Wextra -Isrc -MMD -MP -pthread
endif

SOURCES = src/main.cpp src/app.cpp src/ui.cpp src/audio.cpp src/fft.cpp \
          src/track.cpp src/canvas.cpp $(PLATFORM_SOURCES)
OBJECTS = $(SOURCES:src/%.cpp=build/obj/%.o) build/obj/miniaudio_impl.o
DEPS = $(OBJECTS:.o=.d)

all: $(EXE)

build:
	$(MKDIR_BUILD)

build/obj: | build
	$(MKDIR_OBJ)

build/obj/%.o: src/%.cpp | build/obj
	$(CXX) $(CXXFLAGS) -c $< -o $@

build/obj/miniaudio_impl.o: src/miniaudio_impl.cpp vendor/miniaudio.h | build/obj
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(EXE): $(OBJECTS)
	$(CXX) $(CXXFLAGS) $(OBJECTS) -o $@ $(LD_LIBS)

$(DEMO_EXE): tools/make_demo.cpp | build
	$(CXX) -std=c++14 -O2 $< -o $@

demo: $(DEMO_EXE)
	$(DEMO_EXE) music

clean:
	$(RM_OBJ)
	$(RM_EXE)
	$(RM_DEMO)

-include $(DEPS)

.PHONY: all demo clean
