@echo off
setlocal
pushd "%~dp0.." || exit /b 1
if not exist build mkdir build
set "RN=third_party\rnnoise"
for %%S in (%RN%\src\*.c) do (
    zig cc -target x86_64-windows-gnu -std=c99 -O2 -fvisibility=hidden -DDISABLE_DEBUG_FLOAT -I%RN%\include -I%RN%\src -c "%%S" -o build\rn-%%~nS.obj || goto failed
)
(
    for %%S in (%RN%\src\*.c) do echo build/rn-%%~nS.obj
) > build\rnnoise.rsp || goto failed
copy /Y "%RN%\RNNOISE-LICENSE.txt" build\ >nul || goto failed
for %%F in (Limit Clean Gate Tune Echo Space RNNoise) do (
    call :effect %%F || goto failed
)
popd
exit /b 0
:effect
set "RN_LINK="
if "%1"=="RNNoise" set "RN_LINK=@build/rnnoise.rsp"
    zig c++ -target x86_64-windows-gnu -std=c++17 -Isrc -O2 -s -DNOMINMAX -DUNICODE -D_UNICODE -DMR_EFFECT=%1 -shared plugins/legacy.cpp %RN_LINK% -luser32 -lgdi32 -lcomctl32 -o build/MicRack-%1.dll || exit /b 1
    zig c++ -target x86_64-windows-gnu -std=c++17 -Isrc -O2 -s -DNOMINMAX -DUNICODE -D_UNICODE -DMR_EFFECT=%1 -shared plugins/modern.cpp %RN_LINK% -o build/MicRack-%1.vst3 || exit /b 1
exit /b 0
:failed
popd
exit /b 1
