@echo off
setlocal

set VCVARS="C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"

if not exist %VCVARS% (
  echo vcvars64.bat not found at %VCVARS%
  exit /b 1
)

call %VCVARS% >nul

if not exist build mkdir build

set OUT=build\dropspot.exe
set OUTTMP=build\dropspot.new.exe

del /f /q %OUTTMP% 2>nul

cl /nologo /std:c11 /O2 /W4 /Gy /Gw /Zc:inline /Ivendor /Isrc ^
  src\main.c src\clay_impl.c src\items.c src\clipboard.c src\selection_payload.c src\preview.c src\dragdrop_ole.c src\ui.c src\icon_wic.c src\dwrite_text.cpp ^
  /Fo:build\ /Fe:%OUTTMP% ^
  user32.lib gdi32.lib shell32.lib ole32.lib windowscodecs.lib msimg32.lib d2d1.lib dwrite.lib ^
  /link /INCREMENTAL:NO /OPT:REF /OPT:ICF

move /y %OUTTMP% %OUT% >nul 2>nul
if not exist %OUT% (
  echo already in-use, using %OUTTMP%
)

endlocal
