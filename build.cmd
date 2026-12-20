@echo off
setlocal
pushd "%~dp0" || exit /b 1
if not exist build mkdir build
set "WIN=zig c++ -target x86_64-windows-gnu -std=c++17 -Isrc -Iplugins -Iapo -O2 -s -DUNICODE -D_UNICODE -DNOMINMAX"
set "GUI=-municode -Wl,--subsystem,windows"
zig rc /c 65001 /y /fo build/micrack.res src/micrack.rc || goto failed
%WIN% src/main.cpp build/micrack.res %GUI% -lole32 -lcomdlg32 -luuid -lcomctl32 -lavrt -luser32 -lgdi32 -lshell32 -ladvapi32 -o build/MicRack.exe || goto failed
call plugins\build.cmd || goto failed
%WIN% -shared apo/effect.cpp @build/rnnoise.rsp -lole32 -luuid -ladvapi32 -o build/MicRackAPO.dll || goto failed
pushd build || goto failed
>MicRackSetup.rc echo 101 RCDATA "MicRackAPO.dll"
zig rc /y /fo MicRackSetup.res MicRackSetup.rc || goto resource_failed
popd
%WIN% %GUI% apo/setup.cpp build/MicRackSetup.res -lole32 -lshell32 -ladvapi32 -luser32 -luuid -o build/MicRackSetup.exe || goto failed
%WIN% -municode tests/apo_windows.cpp -lole32 -luuid -o build/apo_windows.exe || goto failed
%WIN% -shared src/lowcut.cpp -o build/MicRack-LowCut.dll || goto failed
%WIN% -shared src/vst3_gain.cpp -o build/MicRack-Gain.vst3 || goto failed
popd
exit /b 0
:resource_failed
popd
:failed
popd
exit /b 1
