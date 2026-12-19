@echo off
setlocal
pushd "%~dp0.." || exit /b 1
if not exist build mkdir build
for %%F in (Limit Clean Gate Tune Echo Space) do (
    zig c++ -target x86_64-windows-gnu -std=c++17 -Isrc -O2 -s -DNOMINMAX -DUNICODE -D_UNICODE -DMR_EFFECT=%%F -shared plugins/legacy.cpp -luser32 -lgdi32 -lcomctl32 -o build/MicRack-%%F.dll || goto failed
    zig c++ -target x86_64-windows-gnu -std=c++17 -Isrc -O2 -s -DNOMINMAX -DUNICODE -D_UNICODE -DMR_EFFECT=%%F -shared plugins/modern.cpp -o build/MicRack-%%F.vst3 || goto failed
)
popd
exit /b 0
:failed
popd
exit /b 1
