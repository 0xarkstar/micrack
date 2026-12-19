# MicRack

[한국어](README.md) · **English**

**Add VST effects to your headset mic and switch between dry and processed sound in your own headphones.** MicRack is an open-source preview for Windows 10 and 11 x64. It is designed for Discord and in-game voice chat at home or in a PC café, with no external audio interface required. Built-in and USB mics work as inputs too.

- **To hear yourself**, you only need a mic and headphones. Local monitoring requires no virtual device or installer.
- **To send processed audio to teammates**, you need a virtual audio device such as [VB-CABLE](https://vb-audio.com/Cable/). Your game must allow that device as a microphone input.
- GitHub’s **Code → Download ZIP** contains source files. [Build from source](#build-from-source) or extract a prepared `MicRack-win-x64.zip` into one folder.

## Start with a headset

The app uses Korean labels. The steps below include the labels you will see.

1. Turn your headset volume down. Open `MicRack.exe`, choose your headset mic under **입력** (Input) and set **송출** (Output) to **송출 안 함 · 모니터링만** (Monitor only).
2. Click **게임용 불러오기** (Load Gaming). If your room is noisy, compare **PC방용 불러오기** (Load PC café). Stop audio before switching presets.
3. Under **헤드폰 모니터링 → 기기** (Headphone monitoring → Device), choose your headset. Select **효과음 듣기** (Processed), then **시작** (Start). Monitoring defaults to off and the monitor volume starts at 25%.
4. Speak normally and switch between **원음 듣기** (Dry) and **효과음 듣기**. Monitor mode and **듣기 음량** (Monitor volume) affect only your headphones. **꺼짐** (Off) leaves a separate voice chat output running.

| Preset | Active effects | Added effect latency |
|---|---|---|
| Gaming | Gate → Limit | 0 ms |
| PC café | Clean → Gate → Limit | About 10.7 ms |
| Voice chain | Limit → Clean → Gate → Limit | About 10.7 ms |

Gaming reduces low-level sound between words and limits loud peaks. PC café adds suppression of steady noise such as fans. Nearby conversations and sudden keystrokes may still be audible. **음성 체인 불러오기** (Load voice chain) also loads pitch correction, echo and reverb with those three effects switched off. See the [guide to all six effects](EFFECTS.en.md).

## Route to Discord and in-game voice chat

1. If VB-CABLE is installed, press **중지** (Stop). Keep your physical headset mic under **입력**, choose **CABLE Input** under **송출**, then press **시작**.
2. In Discord and your game, choose **CABLE Output** as the microphone. Keep playback on your headset. If words get cut off, try using noise suppression in just one place.
3. If you hear your voice twice, turn off headset sidetone or mic monitoring in other apps. Selecting both ends of one cable as MicRack’s input and output creates a feedback loop.

```text
Headset mic ─┬─ Dry ───────────────────────┐
             └─ VST → Output gain ─┬─ Wet ┴─ Monitor mode → Monitor volume → Headset
                                   └─ CABLE Input → CABLE Output → Discord / Game
```

**At a PC café**, use only software and devices allowed by the venue. Without a virtual device, you can still preview effects on headphones. Selecting the physical mic directly in a game sends that mic’s signal. Leave any driver installation to the administrator. Before leaving, restore your previous game and Discord inputs and close MicRack.

MicRack leaves Windows defaults unchanged and installs no drivers. The project’s own virtual mic driver is an unsigned development build. Losing the monitoring output alone leaves voice chat running if the mic and send device stay connected. Unplugging a USB headset that also provides the mic stops processing. After reconnecting, press **중지 → 새로 고침** (Stop → Refresh) and reselect the device.

## How much delay will I hear?

- **효과 지연** (Effect latency) sums the delays reported by enabled plug-ins at 48 kHz. Gaming adds zero fixed effect latency. Your mic, Windows buffers and headphones still introduce delay.
- **예상 듣기 지연** (Estimated monitor latency) adds the age of a captured frame at headset submission to the playback time already queued. Processed monitoring also includes effect latency. A dash means timing is unavailable or monitoring is off.
- Hardware processing and wireless transport may add further delay. The time to reach a teammate through a virtual cable, chat app and network is separate. MicRack reads third-party plug-in latency on load and start. Restart processing after changing a setting that affects latency.
- If the delay distracts you, try Gaming or switch to Dry. You can also mute just your own monitoring during a match.

## Configure effects

- Use **VST 파일** for a 64-bit VST2 DLL or a single VST3 file. For a bundle, use **VST3 폴더** (VST3 folder) and select the individual folder ending in `.vst3`. If a VST3 module contains multiple effects, MicRack opens the first compatible one.
- Select an effect and press **설정 열기** (Open settings) to open its editor. If the effect has no editor, use the slider to adjust its exposed parameters. The example low-cut filter starts at 80 Hz and the gain effect starts at 50%.
- Effects run from top to bottom in **효과 순서** (Effect order). Press **중지** before adding effects, removing them with **목록에서 제거** (Remove), or reordering them with **위로** (Up) and **아래로** (Down).
- **모든 효과 우회** (Bypass all) and **효과 끄기** (Disable effect) also affect the outgoing signal. **출력 조절** (Output gain) starts at −12 dB and applies to the outgoing signal and processed monitor audio. Only the monitor volume applies to the raw monitor signal.
- If a VST3 effect reports a processing error, MicRack silences the processed output. Disable the effect or stop processing and remove it. Plug-ins run inside the app, so load only files you trust.

## Compatibility and testing

MicRack processes 32-bit floating-point audio at 48 kHz in WASAPI shared mode. It supports mono and stereo audio effects. Virtual instruments, MIDI, 32-bit DLLs and external sidechains are unsupported. Closing the window stops processing and discards settings. MicRack does not register a system-wide audio processing object (APO).

The app is an unsigned preview. Builds and signal processing tests ran on macOS. Windows hardware latency, sound quality, real PC café noise, specific game inputs and commercial plug-in compatibility still need testing.

## Build from source

### Build the app and plug-ins on Windows

Set up [Zig 0.16.0](https://ziglang.org/download/) and confirm the version with `zig version`. In the source directory, open Command Prompt (`cmd.exe`) and run these commands in order.

```bat
if not exist build mkdir build
zig rc /c 65001 /y /fo build/micrack.res src/micrack.rc
zig c++ -target x86_64-windows-gnu -std=c++17 -Isrc -O2 -s -DUNICODE -D_UNICODE -DNOMINMAX -municode -Wl,--subsystem,windows src/main.cpp build/micrack.res -lole32 -lcomdlg32 -luuid -lcomctl32 -lavrt -luser32 -lgdi32 -o build/MicRack.exe
zig c++ -target x86_64-windows-gnu -std=c++17 -Isrc -O2 -s -shared src/lowcut.cpp -o build/MicRack-LowCut.dll
zig c++ -target x86_64-windows-gnu -std=c++17 -Isrc -O2 -s -shared src/vst3_gain.cpp -o build/MicRack-Gain.vst3
call plugins\build.cmd
```

The `build` folder now contains the app, both examples and all six effects in both formats. To build just the six effects, run only `plugins\build.cmd`. These commands do not install a driver.

### Test and cross-compile the Windows package on macOS

You’ll need Xcode Command Line Tools (a C++17 compiler, `make` and `objdump`), Zig 0.16.0, Python 3, `zip` and `unzip`.

```sh
make test
make package
```

`make test` checks plug-in loading, signal processing, monitoring and virtual audio transport. `make package` cross-compiles the app and plug-ins, then checks the contents and binary formats in `dist/MicRack-win-x64.zip`. Use `make effects` for the FX-only ZIP, or `make -B all` to rebuild and rerun all app checks.

The separate virtual microphone build also requires LLVM 21 and LLD 21. Read the [driver development guide](https://github.com/0xarkstar/micrack/blob/main/driver/README.en.md) before running `make driver`.

## Contributing and licensing

When reporting a problem, include the Windows version, audio devices, plug-in names and versions, steps to reproduce and what happened. Keep personal recordings and commercial plug-in binaries out of reports. Include a test or reproduction steps with code changes.

The MicRack app, examples, plug-ins and driver source are available under the [MIT License](LICENSE). The VST3 interface declarations in `src/vst3_abi.hpp` are covered by Steinberg’s MIT license. The app package includes both notices in `LICENSE` and `VST3-LICENSE.txt`. VB-CABLE and third-party plug-ins are distributed separately under their providers’ terms.
