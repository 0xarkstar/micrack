# MicRack

[한국어](README.md) · **English**

MicRack applies noise reduction, gating, limiting and other effects to your microphone on Windows 10 and 11 x64. Select **the same microphone** in Discord and your games. MicRack registers a Windows stream effect (SFX APO) directly on the microphone’s capture path. It uses no kernel driver.

**Unmute the player and listen to the first four seconds.** You’ll hear the same synthesized sound before and after the low-cut filter.

https://github.com/user-attachments/assets/c44a4659-d98b-4855-8859-4705ae4ebc82

[Download the original English MP4](https://github.com/0xarkstar/micrack/raw/refs/heads/main/media/MicRack-en.mp4) · [Video cover](media/MicRack-en.jpg) · 22 seconds · 1080p · 16:9

This 3D animation contains no live microphone recordings.

**This unsigned development build has yet to be tested on Windows hardware.** You can preview effects in headphones without registering the APO.

GitHub’s **Code → Download ZIP** includes the source and both videos in `media/`. [Build from source](#build-from-source) or, if you have `MicRack-win-x64.zip`, extract all files into one folder. The app interface is in Korean.

## Use MicRack with Discord and games

1. Open `MicRack.exe` and select your physical microphone under **입력** (Input). Turn on audio enhancements for that microphone in Windows.
2. The first time you use each microphone, click **마이크 등록** (Register microphone). Approve the Windows User Account Control (UAC) prompt as an administrator. Check the microphone and the Windows account that will control the effects, then confirm.
3. Check **마이크에 적용** (Apply to microphone). Choose **게임용 불러오기** (Gaming), **PC방용 불러오기** (PC café) or **음성 체인 불러오기** (Full voice chain). Press **시작** (Start) and keep MicRack running under the registered Windows account.
4. In Discord or your game, select **the same microphone you chose in step 1**. Reopen apps that were using the microphone during registration. If the change still hasn’t taken effect, restart Windows. Setup won’t restart Windows automatically.

**APO 대기 중** (Waiting for APO) means the original signal may still be transmitted, including during startup. **마이크 APO 처리 확인** confirms processing on at least one stream from this microphone. Check the input in your voice chat app before joining a call.

Other apps using this microphone may also receive the processed audio. Apps that capture in RAW or exclusive mode or bypass Windows audio effects won’t receive MicRack’s processing.

**Stopping processing or closing MicRack normally restores the original microphone signal.** If the app stops sending status updates, the original signal returns after about a second. To keep conversations private, mute the microphone itself.

### Registration issues and removal

- `MicRackSetup.exe` contains the `MicRackAPO.dll` resource. Register and remove the effect from the MicRack window. Setup stops if it detects a conflict with existing microphone effects such as SFX or LFX, leaving them intact. Windows permissions can prevent registration. Windows may also refuse to load the unsigned APO after registration.
- At a PC café, check with the administrator before registering. If you don’t have permission, use the headphone preview below.
- Registration persists after you close the app. To remove it, press **중지** (Stop), select the microphone, click **등록 해제** (Unregister) and confirm as an administrator. Reopen apps using the microphone and restart Windows if needed.

## Preview in headphones

1. Turn down your headphones and select a microphone under **입력**. For preview only, leave **마이크에 적용** unchecked and load a preset.
2. In **헤드폰 모니터링** (Headphone monitoring), select your headphones under **기기** (Device). Choose **효과음 듣기** (Processed) and press **시작**. Monitoring defaults to **꺼짐** (Off) and **듣기 음량** (Monitor volume) starts at 25%.
3. Switch between **원음 듣기** (Dry) and **효과음 듣기** as you speak. Monitor mode and volume affect only your headphones. You can turn monitoring off while keeping the microphone effects active.

Disconnecting the microphone stops processing. The device list refreshes automatically. Reconnect the microphone, select it and press **시작**.

## Presets and latency

| Preset | Effects enabled by default | Delay added by effects at 48 kHz |
|---|---|---|
| Gaming | Gate → Limit | 0 ms |
| PC café | Clean → Gate → Limit | About 10.7 ms |
| Full voice chain | Limit → Clean → Gate → Limit | About 10.7 ms |

Gaming reduces noise between phrases and limits peaks. Try PC café for steady fan noise. Nearby voices and keystrokes may still come through. The full voice chain also includes Tune, Echo and Space, initially disabled. See [how to adjust all six effects](EFFECTS.en.md).

**출력 조절** (Output gain) starts at 0 dB and controls the final output and processed monitor signal. **효과 지연** (Effect latency) adds up the delays reported by enabled effects. **예상 듣기 지연** (Estimated monitor latency) estimates the delay in your headphones. It may omit hardware processing or wireless transmission time and does not measure when teammates hear you.

## How microphone processing works

- **When you use only effects loaded by a preset button**, the APO processes microphone audio directly. This also works with microphones that lack WASAPI RAW support. On those devices you can monitor only the processed signal while applying effects to the microphone.
- Adding any effect via **VST 파일** (VST file) or **VST3 폴더** (VST3 folder) moves the entire chain to `MicRack.exe`, even for a bundled plug-in. The app captures the microphone through WASAPI RAW and processes audio at 48 kHz. The APO feeds the result back into the same microphone stream. MicRack keeps VST plug-ins out of the Windows audio engine. The queue reserves 480 frames (10 ms) of headroom. Actual end-to-end latency can be longer. Late audio can cause brief silence.
- **Without RAW support**, uncheck **마이크에 적용** and use headphone preview to try external VST effects or compare dry and processed audio.

The native preset path runs at the capture stream’s sample rate. The APO reports the current processing delay. When using external VSTs it includes their reported delay and the queue reserve. The app’s monitoring estimate excludes the external queue, since headphones receive audio before the queue.

### Add VST effects

Press **중지**. Use **VST 파일** to open a Windows x64 VST2 DLL or a single VST3 file. For a bundle, use **VST3 폴더** to select one folder ending in `.vst3`. Examples include `MicRack-LowCut.dll` (80 Hz low-cut filter) and `MicRack-Gain.vst3` (50% gain).

Effects run from top to bottom. Press **설정 열기** (Open settings) for the plug-in editor or parameter sliders. **효과 끄기** (Disable effect) and **모든 효과 우회** (Bypass all) affect the microphone signal too. If a VST3 processing error silences the processed signal, disable the effect or stop processing and remove it.

MicRack supports mono and stereo effects that process 32-bit floating-point audio. It does not support 32-bit DLLs, virtual instruments, MIDI or external sidechains. Plug-ins run inside the app, so load only files you trust.

## Build from source

### Windows x64

Set up [Zig 0.16.0](https://ziglang.org/download/) and run this command in Command Prompt (`cmd.exe`) from the root of the source tree.

```bat
build.cmd
```

The output goes into `build`. Use `plugins\build.cmd` to build only the six effects. The optional in-process test below checks the APO’s COM interfaces, audio formats and bypass behavior without registration or a microphone.

```bat
build\apo_windows.exe build\MicRackAPO.dll
```

### Test and cross-compile on macOS

You’ll need Xcode Command Line Tools (C++17, `make`, `objdump`), Zig 0.16.0, Python 3, `zip` and `unzip`.

```sh
make all
```

`make all` tests plug-in loading, signal processing, monitoring, APO and VST preset output equivalence, and fallback to the original signal. It simulates registration, removal and conflicts. It also cross-compiles for Windows x64 and checks the contents and binary formats in `dist/MicRack-win-x64.zip` and `dist/MicRack-FX-win-x64.zip`. Use `make windows` to build only the Windows binaries.

Registration and microphone capture on Windows, headset latency, input in Discord and games, and commercial plug-in compatibility remain unverified.

## Contributing and licensing

When reporting a problem, include your Windows version, microphone model, preset or plug-in name and version, steps to reproduce and what happened. Omit personal recordings and commercial plug-in binaries. Include a test or reproduction steps with code changes.

The MicRack app, APO, setup tool, examples and plug-ins are available under the [MIT License](LICENSE). The VST3 interface declarations in `src/vst3_abi.hpp` are covered by Steinberg’s MIT license. Both ZIPs include `LICENSE` and `VST3-LICENSE.txt`.
