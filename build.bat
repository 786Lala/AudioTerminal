@echo off
setlocal
pushd "%~dp0"
if not exist build mkdir build
if not exist build\obj mkdir build\obj

set CXX=g++
set CXXFLAGS=-std=c++14 -O2 -Wall -Wextra -Isrc -static-libgcc -static-libstdc++
set LDLIBS=-lole32 -luuid -lwinmm -lksuser -lshlwapi -lshell32

if not exist build\obj\miniaudio_impl.o (
  echo [1/2] compiling audio backend ^(one-time, takes a moment^)...
  %CXX% %CXXFLAGS% -c src\miniaudio_impl.cpp -o build\obj\miniaudio_impl.o
  if errorlevel 1 goto :fail
)

echo [2/2] compiling MiniTune...
%CXX% %CXXFLAGS% src\main.cpp src\app.cpp src\ui.cpp src\audio.cpp src\fft.cpp src\track.cpp src\term.cpp src\canvas.cpp src\download.cpp src\platform.cpp build\obj\miniaudio_impl.o -o build\minitune.exe %LDLIBS%
if errorlevel 1 goto :fail

echo Built build\minitune.exe
popd
endlocal
exit /b 0

:fail
echo Build failed.
popd
endlocal
exit /b 1
