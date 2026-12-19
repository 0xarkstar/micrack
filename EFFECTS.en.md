# MicRack FX

[한국어](EFFECTS.md) · **English**

Six original microphone effects for Windows x64. Each one is available as a VST2 DLL and a VST3 file. The effects run locally without downloading other plug-ins or trained models.

## Get started

- **MicRack**. Extract the app ZIP into one folder. With audio stopped, click **음성 체인 불러오기** (Load voice chain). Keep all six DLLs next to the app. MicRack asks before replacing an existing chain and keeps it intact if a plug-in fails to load.
- **VST2 hosts such as Equalizer APO**. Extract `MicRack-FX-win-x64.zip` to a permanent folder. Add the DLLs in the order below. In Equalizer APO, check that the target device is your microphone, use **Open panel** to adjust the controls, then save your configuration.
- **VST3 hosts**. Open the matching `.vst3` file and use the host’s parameter controls. Use one format per slot. If Equalizer APO already processes your microphone, avoid applying the same chain a second time in MicRack.

## Headset presets

- **게임용 불러오기** (Gaming) loads Gate and Limit. Start here for fast monitoring. Raise Gate’s `Thresh` just above the idle noise between words.
- **PC방용 불러오기** (PC café) puts Clean before Gate and Limit. Compare your normal and quiet voice while typing. If the start of a word disappears, lower Gate’s `Thresh` or Clean’s `Reduce`. Neither effect can reliably isolate another speaker next to you.

Each preset replaces the current list after confirmation. The seven slots below belong to the full voice chain. All three presets keep the input, output and headphone selections unchanged.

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

Start with low headphone volume. Compare **원음 듣기** (Dry) and **효과음 듣기** (Processed) as you speak. Select an effect and click **설정 열기** (Settings) to adjust it. Enable vocal effects one at a time with **효과 켜기** (Enable). The two limiter instances have independent settings.

## Controls

- Lower **Limit**’s `Thresh` to raise quiet sounds. `Ceiling` sets the maximum sample peak in dBFS. `Release` controls gain recovery. This limiter does not measure intersample peaks. Additional gain applied by the host can exceed the ceiling.
- **Clean** estimates the noise floor in individual frequency bands. `Reduce` sets attenuation. If a low fan rumble masks the first syllable, raise `Sense` or lower `Reduce`. Increase `Hold` if word endings cut out. Steady tones below 70 Hz can be attenuated. Other voices and short transients such as keystrokes may pass through. Clean uses spectral processing and does not run the RNNoise neural network.
- Set **Gate**’s `Thresh` just above the background level. `Slope` controls downward expansion below threshold and `Range` sets maximum attenuation. Shorten `Attack` if initial syllables fade in late. Increase `Hold` or `Release` if word endings disappear.
- **Tune** tracks single notes from 80 to 800 Hz. Choose the song’s `Root` and `Scale` (Chrom., Major or Minor). `Amount` sets correction strength. Lower `Speed` for faster correction. `Gate` sets the detection threshold and `Ref` sets the A4 reference. Use `Vibrato` for pitch depth, `VibRate` for its speed and `Mix` for the dry/wet balance. Chords and MIDI input are unsupported.
- **Echo** offers 10–1,500 ms of delay with `Time`. `Feedbck` sets how much audio feeds the next repeat. Turn on `Ping` to alternate repeats between channels, starting on the left. Set the repeat level with `Mix`.
- Raising **Space**’s `Size` lengthens the decay and softens high frequencies. Use `Mix` to balance the source and the reverb.

## Latency and testing

At 48 kHz, Clean adds 512 samples (about 10.7 ms) and Tune adds 672 samples (14 ms). Using both adds about 24.7 ms before device and host buffering. The other four effects add no fixed delay to the dry signal.

These preview builds were cross-compiled for Windows x64. Dynamic loading and synthetic signal tests ran on macOS. Real Windows microphones and third-party hosts have yet to be tested. [Source and build instructions](https://github.com/0xarkstar/micrack/blob/main/README.en.md) · [MIT License](LICENSE)
