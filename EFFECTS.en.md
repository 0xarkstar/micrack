# MicRack FX

[한국어](EFFECTS.md) · **English**

Seven microphone effects for Windows 10 and 11 x64. Use them in MicRack presets or open each effect as a VST2 DLL or VST3 file in another host. The effects run locally without downloading other plug-ins or trained models.

## Get started in MicRack

1. Extract the app ZIP into one folder, keeping all seven effect DLLs next to `MicRack.exe`. Select your microphone under **입력** (Input).
2. For preview only, leave **마이크에 적용** (Apply to microphone) unchecked. Under **헤드폰 모니터링** (Headphone monitoring), select a device and **효과음 듣기** (Processed). Monitoring defaults to off and the monitor volume starts at 25%.
3. To use effects in Discord or games, follow the [app guide](https://github.com/0xarkstar/micrack/blob/main/README.en.md) to register your microphone once. Check **마이크에 적용** and choose that same microphone in your chat app or game.
4. Load one of the presets below and press **시작** (Start). **출력 조절** (Output gain) starts at 0 dB. Select an effect and click **설정 열기** (Settings) to adjust it.

The APO on the registered microphone processes effects loaded with preset buttons directly. Manually adding any plug-in via **VST 파일** (VST file) or **VST3 폴더** (VST3 folder) moves the entire chain to `MicRack.exe`, even for a bundled effect. Applying that chain to the microphone requires WASAPI RAW support. Without RAW, you can apply presets to your microphone and monitor the processed signal. Switch to preview only to use external VST effects or compare dry and processed audio.

## Choose a preset

- **게임용 불러오기** (Gaming) loads Gate and Limit. Start here for fast monitoring. Raise Gate’s `Thresh` just above the idle noise between words.
- **PC방용 불러오기** (PC café) loads Limit → RNNoise → Gate → Limit. The first limiter raises low-level speech by up to 10 dB before suppression. The final limiter adds up to 5 dB and caps the sample peak at −1 dBFS. Try speaking softly while typing. Reduce the first limiter’s gain by moving its threshold toward 0 dB if loud speech sounds flattened.
- **음성 체인 불러오기** (Full voice chain) loads the seven slots below. Use **효과 켜기** (Enable) to add Tune, Echo and Space one at a time as needed.

Press **중지** (Stop) before changing presets. MicRack asks before replacing the current list and keeps it intact if a plug-in fails to load.

## Voice chain

| Order | Plug-in | Starts | Purpose |
|---|---|---|---|
| 1 | MicRack-Limit | On | Raise the input level while controlling peaks. |
| 2 | MicRack-Clean | On | Reduce steady background noise during speech. |
| 3 | MicRack-Gate | On | Lower residual noise between phrases. |
| 4 | MicRack-Tune | Off | Correct the pitch of a single vocal line. |
| 5 | MicRack-Echo | Off | Add rhythmic repeats. |
| 6 | MicRack-Space | Off | Add room or hall ambience. |
| 7 | MicRack-Limit | On | Limit final peaks after the effects. |

The two limiters have independent settings. Start with low headphone volume and compare **원음 듣기** (Dry) and **효과음 듣기** in preview mode as you speak.

Each limiter defaults to a −6 dB threshold and a −1 dB ceiling. Each adds 5 dB to quiet sounds before peak limiting. With both enabled, check background noise between words and use **출력 조절** for the final level.

## Controls

- Lower **Limit**’s `Thresh` to raise quiet sounds. `Ceiling` sets the maximum sample peak in dBFS. `Release` controls gain recovery. This limiter does not measure intersample peaks. Additional gain applied by the host can exceed the ceiling.
- **RNNoise** includes the Xiph model and runs offline. The PC café preset sets the voice probability threshold VAD to 0.60, Hold to 300 ms and Mix to 100%. The stand-alone plug-in starts at VAD 0.40. If a word starts late, try lowering VAD toward 0.40. Raise Hold for missing word endings. A VAD of zero leaves noise suppression on while disabling the voice gate. Mix blends time-aligned dry and processed audio. RNNoise can pass speech from people nearby.
- **Clean** estimates the noise floor in individual frequency bands. `Reduce` sets attenuation. If a low fan rumble masks the first syllable, raise `Sense` or lower `Reduce`. Increase `Hold` if word endings cut out. Steady tones below 70 Hz can be attenuated. Other voices and short transients such as keystrokes may pass through. Clean uses spectral processing and does not run the RNNoise neural network.
- Set **Gate**’s `Thresh` just above the background level. `Slope` controls downward expansion below threshold and `Range` sets maximum attenuation. Shorten `Attack` if initial syllables fade in late. Increase `Hold` or `Release` if word endings disappear.
- **Tune** tracks single notes from 80 to 800 Hz. Choose the song’s `Root` and `Scale` (Chrom., Major or Minor). `Amount` sets correction strength. Lower `Speed` for faster correction. `Gate` sets the detection threshold and `Ref` sets the A4 reference. Use `Vibrato` for pitch depth, `VibRate` for its speed and `Mix` for the dry/wet balance. Chords and MIDI input are unsupported.
- **Echo** offers 10–1,500 ms of delay with `Time`. `Feedbck` sets how much audio feeds the next repeat. Turn on `Ping` to alternate repeats between channels, starting on the left. Set the repeat level with `Mix`.
- Raising **Space**’s `Size` lengthens the decay and softens high frequencies. Use `Mix` to balance the source and the reverb.

## Use another VST host

Extract `MicRack-FX-win-x64.zip` to a permanent folder and add effects in the order shown above. Open `.dll` files in a VST2 host or `.vst3` files in a VST3 host and use the host’s parameter controls. Use one format per slot and avoid applying the same effects twice to one microphone.

## Latency and testing

At 48 kHz, Clean adds 512 samples (about 10.7 ms) and Tune adds 672 samples (14 ms). Using both adds about 24.7 ms. RNNoise processes audio internally at 48 kHz and adds 1,440 samples (30 ms) at that rate. The other four effects add no fixed delay to the dry signal. Applying external VST effects to the microphone reserves 480 frames (10 ms) in the 48 kHz processing queue. Actual latency depends on device and host buffering.

This is an unsigned development build. Tests on macOS cover dynamic loading, synthetic signals and comparisons of APO and VST preset output. Windows hardware and third-party hosts remain untested. [Source and build instructions](https://github.com/0xarkstar/micrack/blob/main/README.en.md) · [MIT License](LICENSE)

MicRack code is MIT-licensed. The bundled Xiph RNNoise library and model use BSD-3-Clause. Retain RNNOISE-LICENSE.txt and VST3-LICENSE.txt with binary distributions.
