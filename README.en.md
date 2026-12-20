# MicRack

[한국어](README.md) · **English** · [Effect controls](EFFECTS.en.md) · [Benchmarks](BENCHMARKS.md)

Hear your own mic in headphones, reduce keyboard noise and keep using the same headset mic in Discord and games. MicRack runs on **Windows 10 and 11 x64** without an external audio interface. The app interface is in Korean.

**[Download the Windows app](https://github.com/0xarkstar/micrack/releases/download/v0.2.0-preview.1/MicRack-win-x64.zip)** · [Get the seven VST2 and VST3 effects only](https://github.com/0xarkstar/micrack/releases/download/v0.2.0-preview.1/MicRack-FX-win-x64.zip)

> Unsigned preview. Registration and live voice chat on Windows hardware remain unverified. You can preview the sound in headphones without registering your microphone.

## Hear the difference

Turn sound on. Compare **the input at 1.5 seconds** with **the PC café preset at 6 seconds**. Both use the same Korean speech and typing recordings mixed offline, with matched voice levels.

https://github.com/user-attachments/assets/9a466951-9e83-43c0-b234-d41e45c00f6d

[Download the 26-second video](https://github.com/0xarkstar/micrack/raw/refs/heads/main/media/MicRack-en.mp4) · [Poster](media/MicRack-en.jpg) · [Audio credits and method](media/CREDITS.md)

## Listen first

1. Extract the entire app ZIP into one folder and open `MicRack.exe`. It launches `MicRackSetup.exe` when needed. RNNoise and its model are included.
2. Select your headset mic under **입력** (Input). Leave **마이크에 적용** (Apply to mic) off. Select **PC방용 불러오기** (Load PC café).
3. Turn down your headphones. Under **헤드폰 모니터링** (Headphone monitoring), select your headphones in **기기** (Device), choose **효과음 듣기** (Processed) and click **시작** (Start).
4. Speak while typing. Switch between **원음 듣기** (Original) and **효과음 듣기** (Processed). **듣기 음량** changes only the headphone volume. **출력 조절** also changes the final output.

| Use case | Preset button | Active effects | Added delay¹ |
|---|---|---|---:|
| Low-latency monitoring | 게임용 불러오기 · Gaming | Gate → Limit | 0 ms |
| Typing while speaking | PC방용 불러오기 · PC café | Limit → RNNoise → Gate → Limit | 30 ms |
| Steady fan noise or hiss | 음성 체인 불러오기 · Voice | Limit → Clean → Gate → Limit | 10.7 ms |

¹ Fixed effect delay at 48 kHz. Devices, Windows, headphones and the network add latency. Nearby conversations may still come through.

If the beginning of a word fades out, select **RNNoise → 설정 열기** (Settings) and lower `VAD` from 0.60 toward 0.40. Increase `Hold` if word endings drop out. [See all controls](EFFECTS.en.md)

## Use the mic in Discord and games

- **Once per mic** · Click **중지** (Stop) and turn on audio enhancements for that input in Windows. Click **마이크 등록** (Register mic). Confirm the mic and Windows account in the administrator prompt.
- **Each session** · Enable **마이크에 적용** (Apply to mic), load a preset and click **시작** (Start). Keep MicRack running. Select **the same physical microphone** in your voice app. You can turn headphone monitoring off.
- **Before a call** · Test the mic in your voice app. **마이크 APO 처리 확인** means at least one capture stream has processed audio. While **APO 대기 중** (Waiting for APO) appears, listeners may hear the original signal. Reopen apps that had the mic open during registration. Restart Windows if necessary.

**Stopping or closing MicRack restores the original signal.** Use your microphone’s own mute control for privacy. Registration persists. To remove it, stop processing, select the mic and click **등록 해제** (Unregister) before deleting the folder.

<details>
<summary>Upgrades, shared PCs and registration conflicts</summary>

- **Unregister every mic with the previous version** before registering with this build. The previous APO cannot process the new RNNoise preset.
- MicRack uses a Windows stream effect (SFX APO) on your existing mic. It installs no virtual microphone or kernel driver. Registration stops if an existing effect such as Equalizer APO conflicts.
- Windows permissions or device policy may block registration or prevent the unsigned APO from loading. Use headphone preview on a shared PC if the operator cannot authorize registration.
- Other apps using this mic can receive the effect. Apps that bypass Windows effects, including RAW or exclusive capture paths, can receive the original signal.

</details>

<details>
<summary>External VSTs and monitoring</summary>

Click **중지** (Stop) and use **VST 파일** for a Windows x64 VST2 DLL or single VST3 file. Use **VST3 폴더** for a directory ending in `.vst3`. Effects run from top to bottom. Use trusted mono or stereo audio effects. MIDI and instruments are unsupported.

Presets run inside the APO. Adding any VST manually moves the entire chain into the app. Applying that chain to the microphone requires WASAPI RAW capture and uses a 10 ms queue reserve at 48 kHz. If RAW is unavailable, you can still apply built-in presets. Switch off **마이크에 적용** to preview external VSTs and compare original and processed audio.

</details>

<details>
<summary>Build, test and license</summary>

GitHub’s **Code → Download ZIP** contains the source. On Windows, install [Zig 0.16.0](https://ziglang.org/download/) and run `build.cmd` from the project directory. Output goes into `build`. Use `plugins\build.cmd` for the effects only. To check the COM connection without registering a mic, run `build\apo_windows.exe build\MicRackAPO.dll`.

On macOS, use Xcode command line tools, Zig 0.16.0, Python 3, zip and unzip. Run `make -j 3 all` to test signal processing, APO and VST parity, monitoring and registration logic, then cross-compile and verify both Windows ZIPs.

MicRack’s own code is [MIT-licensed](LICENSE). [Xiph RNNoise and its weights](https://github.com/0xarkstar/micrack/tree/main/third_party/rnnoise) use BSD-3-Clause. Keep `LICENSE`, `RNNOISE-LICENSE.txt` and `VST3-LICENSE.txt` with binary distributions. [Media credits and license](media/CREDITS.md) apply separately.

</details>
