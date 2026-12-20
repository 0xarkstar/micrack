# 헤드셋 마이크 비교 / Headset mic tests

[한국어 안내](README.md) · [English guide](README.en.md) · [A/B 영상 / Audio demo](media/CREDITS.md)

**키보드 옆에서 작게 말한다면 PC방용을, 효과의 추가 지연을 피하려면 게임용을 먼저 써 보세요.** 일정한 백색 잡음에는 음성 체인의 Clean이 더 효과적이었습니다. 모든 수치는 녹음에 효과를 적용한 결과입니다. 실제 PC방, Windows 장치, 디스코드의 왕복 지연은 측정하지 않았습니다.

**Start with PC café for quiet speech over typing, or Game for monitoring with no added DSP delay.** The Voice preset with Clean performed better on steady white noise. We processed recordings offline. An actual PC café, Windows hardware and round-trip chat latency remain untested.

## 프리셋 선택 / Picking a preset

한국어 발화 16개 중 앞 8개로 설정 10가지를 비교하고, 뒤 8개로 아래 결과를 확인했습니다. 첫 다섯 수치는 출력 SI-SDR 중앙값(dB)입니다. 높을수록 잡음과 음성 변형이 적습니다. 각 열 안에서 비교하세요. 마지막 두 열에는 작은 목소리의 추정 증폭량과 효과의 고정 지연을 표시했습니다.

We tuned ten settings on the first eight of 16 Korean excerpts. This table uses only the other eight. The first five numbers are median output SI-SDR in dB. Higher means less residual noise and waveform distortion within that column. The final columns show estimated weak-speech gain and fixed DSP latency.

| 프리셋 / Preset | 작은 목소리 + 타건 / Quiet + keys | 타건 / Keys | 식당 / Cafeteria | 백색 / White | 저역 / Low | 증폭 / Gain (dB) | ms |
|---|---:|---:|---:|---:|---:|---:|---:|
| 원음 / Input | 0.0 | 10.0 | 10.0 | 10.0 | 10.0 | 0.0 | 0 |
| 게임용 / Game | 0.0 | 10.0 | 10.0 | 10.0 | 10.0 | +5.0 | 0 |
| 음성 체인 / Voice | 0.1 | 10.5 | 11.4 | 17.8 | 11.5 | +8.6 | 10.7 |
| 이전 PC방용 / Previous PC café | 0.1 | 10.5 | 11.4 | 17.8 | 11.5 | +3.3 | 10.7 |
| **새 PC방용 / New PC café** | **9.2** | **13.1** | 11.0 | 13.4 | 11.1 | **+14.4** | 30 |

- **타건과 첫 음절** · 보통 목소리 조건에서 말하기 직전 1초의 타건음은 발화 구간 대비 −12.5 dB에서 −48.1 dB로 낮아졌습니다. 반면 발화 첫 100 ms의 음성 성분이 전체보다 6 dB 이상 약해진 경우는 48개 중 2개에서 5개로 늘었습니다. 첫소리가 약하면 VAD를 0.40 쪽으로 낮추세요. 이 수치로 잘린 단어 수는 알 수 없습니다.
- **조용한 환경** · 잡음을 섞지 않은 음성은 이전 PC방용 22.8 dB, 새 PC방용 14.8 dB였습니다. 식당 소음에서도 이점이 작았습니다. 조용한 곳에서는 게임용부터 권합니다.
- **Typing and speech onset** · In the normal typing condition, the second before speech fell from −12.5 to −48.1 dB relative to the speech window. In 5 of 48 trials, up from 2, estimated gain in the first 100 ms fell more than 6 dB below the full-window gain. This does not count lost words. Try lowering VAD toward 0.40 if syllables fade in.
- **Quiet rooms** · With no added noise, the previous and new PC café presets scored 22.8 and 14.8 dB respectively. The new preset also offered little help with cafeteria noise. Try Game in quiet rooms.

## 설정 근거 / How we chose the settings

**Limit (+10 dB) → RNNoise (VAD 0.60, Hold 300 ms, Mix 100%) → Gate → Limit (+5 dB)**

첫 Limit은 감지 전에 작은 신호를 키웁니다. RNNoise는 말하는 중에도 타건음을 줄이고, Gate는 말하지 않을 때 남은 작은 소리를 줄입니다. 두 Limit의 문턱은 각각 −11, −6 dB이고 상한은 모두 −1 dBFS입니다. 설정을 고른 8개 발화에서 VAD를 0.40에서 0.60으로 높이자 발화 전 상대 타건음은 −40.0에서 −56.4 dB로 줄고, 작은 목소리와 타건 조건 점수는 둘 다 9.39 dB였습니다. 더 큰 증폭 조합(+15, +8 dB)은 발화 피크가 상한에 닿았습니다.

The first Limit boosts quiet inputs before detection. RNNoise suppresses typing during speech. Gate attenuates quiet leftovers between phrases. Limit thresholds are −11 and −6 dB with both ceilings at −1 dBFS. On the tuning set, increasing VAD from 0.40 to 0.60 reduced relative pre-speech typing from −40.0 to −56.4 dB. Both scored 9.39 dB on quiet speech with keys. A higher gain pair (+15, +8 dB) reached the ceiling.

## 외부 VST 비교 / Standalone VST comparison

24개 제품군의 26개 파일에 각각 16개 발화와 6개 조건을 적용했습니다. **외부 VST 2,496건**이며 원음 대조군은 별도입니다. ZamGate와 ZamComp는 모노·스테레오를 따로 측정했습니다. 각 효과를 하나만 사용했습니다. 아래 표는 전체 16개 기준이므로 위 프리셋 검증표와 표본 수가 다릅니다.

We ran **2,496 trials** on 26 plug-in files from 24 families, excluding the dry control. ZamGate and ZamComp each include mono and stereo variants. Each effect ran alone, on all 16 clips under six conditions. The preset table above uses a smaller evaluation set.

| 효과 / Effect | 용도 / Role | 작은 목소리 + 타건 / Quiet + keys | 타건 / Keys | 식당 / Cafeteria | 백색 / White | 저역 / Low | 무잡음 / Clean | ms |
|---|---|---:|---:|---:|---:|---:|---:|---:|
| 원음 / Input | – | 0.0 | 10.0 | 10.0 | 10.0 | 10.0 | – | 0.00 |
| Werman RNNoise 1.22 | 잡음 제거 / Denoise | 9.3 | 13.0 | 11.0 | 13.4 | 11.1 | 14.9 | 30.00 |
| ZamNoise | 잡음 제거 / Denoise | 0.2 | 10.4 | 11.4 | 16.3 | 11.4 | 120.0 | 0.00 |
| DeHiss | 잡음 제거 / Denoise | −0.1 | 10.0 | 10.0 | 10.0 | 10.0 | 36.6 | 0.00 |
| [Alt Denoiser 1.0.3](https://github.com/Altinus/Alt-Denoiser/releases/tag/v1.0.3) | 잡음 제거 / Denoise | −12.3 | 10.0 | 4.2 | 12.0 | 4.7 | 34.0 | 70.06 |
| [denoize 0.90.2](https://github.com/penguin425/denoize/releases/tag/v0.90.2) | 잡음 제거 / Denoise | 0.0 | 10.0 | 10.0 | 10.0 | 10.0 | 42.9 | 10.00 |
| [DeepFilterNR 0.7.0](https://github.com/Shuichi346/DeepFilterNet3-VST3/releases/tag/v0.7.0) | 잡음 제거 / Denoise | −0.9 | 9.7 | 9.3 | 10.3 | 9.1 | 20.7 | 40.00 |
| SoftGate | 게이트 / Gate | 0.0 | 10.0 | 10.0 | 10.0 | 10.0 | 35.4 | 0.00 |
| ZamGate | 게이트 / Gate | −5.3 | 9.9 | 10.2 | 10.3 | 10.3 | 16.3 | 0.00 |
| ZamGateX2 | 게이트 / Gate | −5.3 | 9.9 | 10.2 | 10.3 | 10.3 | 16.3 | 0.00 |
| Dynamics | 게이트 / Gate | −0.1 | 10.0 | 10.0 | 10.0 | 10.0 | 31.6 | 0.00 |
| 3BandEQ | EQ | −0.8 | 8.0 | 8.9 | 6.9 | 8.7 | 12.8 | 0.00 |
| ZamEQ2 | EQ | −1.6 | 6.3 | 7.3 | 5.4 | 7.3 | 10.0 | 0.00 |
| ZamGEQ31 | EQ | −0.6 | 7.3 | 7.8 | 7.2 | 7.8 | 11.0 | 0.00 |
| ZamDynamicEQ | EQ | −0.3 | 9.6 | 10.0 | 9.8 | 10.0 | 31.9 | 0.00 |
| DeEss | 치찰음 / De-ess | 0.0 | 10.0 | 10.0 | 10.0 | 10.0 | 102.6 | 0.00 |
| ZamComp | 압축 / Compress | 0.1 | 9.6 | 9.4 | 9.4 | 9.4 | 23.6 | 0.00 |
| ZamCompX2 | 압축 / Compress | 0.1 | 9.6 | 9.4 | 9.4 | 9.4 | 23.6 | 0.00 |
| ZaMultiComp | 압축 / Compress | 0.1 | 8.6 | 8.6 | 8.3 | 8.6 | 18.3 | 0.00 |
| Pop2 | 압축 / Compress | 0.0 | 10.0 | 10.0 | 10.0 | 10.0 | 128.2 | 0.02 |
| Pressure5 | 압축 / Compress | 0.0 | 10.0 | 10.0 | 10.0 | 10.0 | 122.9 | 0.02 |
| ADClip7 | 피크 / Peak | 0.0 | 10.0 | 10.0 | 10.0 | 10.0 | 126.0 | 0.00 |
| ClipOnly2 | 피크 / Peak | 0.0 | 10.0 | 10.0 | 10.0 | 10.0 | 120.0 | 0.02 |
| Loud | 피크 / Peak | 0.0 | 10.0 | 10.0 | 10.0 | 10.0 | 127.7 | 0.00 |
| ZaMaximX2 | 피크 / Peak | 0.0 | 10.0 | 10.0 | 10.0 | 10.0 | 128.8 | 10.00 |
| PurestGain | 증폭 / Gain | 0.0 | 10.0 | 10.0 | 10.0 | 10.0 | 128.4 | 0.00 |
| ZamAutoSat | 포화 / Saturation | 0.1 | 10.0 | 9.9 | 10.0 | 10.0 | 45.3 | 0.00 |

- **내장 RNNoise** · VAD 0.40, Hold 300 ms, Mix 100%에서 내장 VST2와 [Werman 1.22](https://github.com/werman/noise-suppression-for-voice/releases/tag/v1.22)의 SI-SDR 값이 96건 모두 소수점 여섯 자리까지 일치했습니다. 이 비교는 같은 Xiph 모델을 쓰는 두 플러그인의 해당 설정에 한정됩니다. PC방용은 앞뒤에 다른 효과도 사용합니다.
- **추가 잡음 제거기** · Alt 기본 최대 감쇠 100 dB에서 작은 목소리 16건 중 11건의 출력 RMS가 −100 dBFS 미만이었습니다. 20 dB로 바꾼 16건에서는 이런 사례가 없었지만 점수는 −0.03 dB였습니다. denoize는 기본 DSP로 시험했습니다. DeepFilterNR은 [추론이 늦으면 원음을 통과](https://github.com/Shuichi346/DeepFilterNet3-VST3/blob/v0.7.0/README.md#latency)시킵니다. 4개 프로세스 동시 실행 결과는 부하 영향을 받아 순위 비교에서 제외했습니다. [Vocal Gate](https://github.com/dan-k-k/vocal-gate/releases/tag/v1.0.5)는 별도 지연 확인 1건에서 750 ms로 측정되어 표에서 제외했습니다.
- **증폭과 피크** · 1 kHz, −0.1 dBFS 사인파 시험에서 호스트가 출력을 제한하기 전 샘플 피크는 PurestGain(+10 dB) +9.9, ZamComp(보상 +6 dB) +5.4, ZaMaximX2(+10 dB, 상한 −1 dBFS) −1.1 dBFS였습니다. 큰 소리를 낼 때도 확인하세요. 이 수치는 트루피크 측정값과 다릅니다.
- **Built-in RNNoise** · At VAD 0.40, 300 ms hold and 100% mix, the bundled VST2 matched [Werman 1.22](https://github.com/werman/noise-suppression-for-voice/releases/tag/v1.22) to six decimal places in SI-SDR for all 96 trials. Both use the same Xiph model. This result covers those settings only. The PC café preset adds other effects.
- **Other denoisers** · At Alt’s default 100 dB maximum attenuation, 11 of 16 quiet trials fell below −100 dBFS output RMS. At 20 dB, none did, but the median score was −0.03 dB. We used denoize’s default DSP. DeepFilterNR can pass through input when inference is late. We excluded its load-sensitive four-process result from ranking. A separate [Vocal Gate](https://github.com/dan-k-k/vocal-gate/releases/tag/v1.0.5) probe measured 750 ms, so we excluded it from the table.
- **Gain and peaks** · With a 1 kHz sine at −0.1 dBFS, sample peaks before host limiting were +9.9 dBFS for PurestGain (+10 dB), +5.4 for ZamComp (+6 dB makeup) and −1.1 for ZaMaximX2 (+10 dB, −1 dBFS ceiling). Check loud speech too. We did not measure true peaks.

<details>
<summary>시험 설정 / Plug-in settings</summary>

VST2 매개변수 순서대로 정규화한 값입니다. ZamNoise는 매번 첫 1초만 잡음을 학습했습니다. Alt는 기본값을 사용했습니다. denoize와 DeepFilterNR은 기본값의 VST3입니다.

Normalized VST2 values follow parameter index order. ZamNoise learned noise only in the first second of each clip. Alt and the two VST3 plug-ins, denoize and DeepFilterNR, used default settings.

[Werman](https://github.com/werman/noise-suppression-for-voice/releases/tag/v1.22) · [Zam](https://github.com/zamaudio/zam-plugins/releases/tag/4.5) · [DISTRHO](https://github.com/DISTRHO/DPF-Plugins/releases/tag/v1.7) · [Airwindows](https://github.com/airwindows/airwindows)

| VST2 | 배포판 / Build | 설정 / Parameters |
|---|---|---|
| RNNoise | Werman 1.22 | 0.4, 0.06, 0, 1 |
| ZamNoise | Zam 4.5 | 1, 0.8 |
| DeHiss | Airwindows | 0.56, 1 |
| SoftGate | Airwindows | 0.43, 0.48, 0.55 |
| ZamGate | Zam 4.5 | 0.00380076, 0.19984, 0.266667, 0.5, 0, 0, 0 |
| ZamGateX2 | Zam 4.5 | 0.00380076, 0.19984, 0.266667, 0.5, 0, 0, 0 |
| Dynamics | Airwindows | 0.2, 0.5, 0.26, 1 |
| 3BandEQ | DISTRHO DPF 1.7 | 0.375, 0.5, 0.53, 0.5, 0.12, 0.0526316 |
| ZamEQ2 | Zam 4.5 | 0.5, 0.166667, 0.347826, 0.5, 0.166667, 0.375, 0.375, 0.375, 0.53125, 0.317073, 0.5, 0.5 |
| ZamGEQ31 | Zam 4.5 | 0.5, 0.1, 0.1, 0.1, 0.15, 0.2, 0.35, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5 |
| ZamDynamicEQ | Zam 4.5 | 0.0990991, 0.158317, 0, 0.125, 0.45, 0.5, 0, 0, 0, 1, 0, 0.4, 0.4, 0, 1 |
| DeEss | Airwindows | 0.55, 0.5, 0.5 |
| ZamComp | Zam 4.5 | 0.0990991, 0.158317, 0.25, 0.105263, 0.575, 0.2, 0, 0 |
| ZamCompX2 | Zam 4.5 | 0.0990991, 0.158317, 0.25, 0.105263, 0.575, 0.2, 0, 0, 0 |
| ZaMultiComp | Zam 4.5 | 0.0990991, 0.0990991, 0.0990991, 0.158317, 0.158317, 0.158317, 0, 0, 0, 0.157895, 0.157895, 0.157895, 0.36, 0.4, 0.43, 0, 0, 0, 0.101449, 0, 1, 1, 1, 0, 0, 0, 0.5 |
| Pop2 | Airwindows | 0.5, 0.5, 0.5, 0.5, 1 |
| Pressure5 | Airwindows | 0.3, 0.25, 1, 0.5, 0.5, 1 |
| ADClip7 | Airwindows | 0.333333, 0.5, 0.5, 0 |
| ClipOnly2 | Airwindows | – |
| Loud | Airwindows | 0.25, 1, 1 |
| ZaMaximX2 | Zam 4.5 | 0.242424, 0.75, 0.966667 |
| ZamAutoSat | Zam 4.5 | – |
| PurestGain | Airwindows | 0.625, 1 |

</details>

## 측정 방법 / Method

- **입력** · [Google FLEURS 한국어 dev](https://huggingface.co/datasets/google/fleurs) 압축 순서에서 100,000바이트 초과, 2,500,000바이트 미만인 첫 16개 WAV를 48 kHz 모노로 변환했습니다. 10 ms 단위 RMS가 파일 내 최댓값의 10%에 처음 도달하기 한 프레임 전부터 3초를 잘라 피크를 −25.3 dBFS로 맞췄습니다. 앞 2초, 뒤 1초를 더했습니다.
- **잡음** · [MS-SNSD](https://github.com/microsoft/MS-SNSD)의 Typing_1과 Typing_2를 번갈아 사용했고 식당은 CafeTeria_1을 사용했습니다. 백색·저역 잡음은 합성했습니다. 발화 구간 기준 신호 대 잡음비는 +10 dB이며, 작은 목소리 조건에서는 타건음을 그대로 두고 목소리만 10 dB 낮췄습니다.
- **실행** · Apple M4의 macOS에서 x86-64(Rosetta)와 arm64용 플러그인을 시험했습니다. 매번 새 인스턴스에 같은 좌우 신호를 480샘플씩 보냈습니다. 48 kHz에서 기준 지연 전후 8샘플 내 상관이 가장 높은 위치를 찾아 정렬했습니다. 표의 지연은 정렬 기준입니다. Alt의 보고 지연은 40 ms, 관측값은 70.06 ms였습니다.
- **해석** · SI-SDR은 원래 음성에 비례하는 성분과 나머지 오차의 에너지 비율입니다. 오차 계산 하한 때문에 무잡음 원음을 그대로 통과시키면 120 dB 근처이고 증폭하면 그 이상일 수 있습니다. 음색을 바꾸는 EQ, 압축의 음질이나 청취 선호도를 이 숫자로 판단하기 어렵습니다. 이번 버전과 설정에서 관측한 결과입니다.
- **Input** · We took the first 16 WAVs in the [FLEURS Korean dev](https://huggingface.co/datasets/google/fleurs) archive larger than 100,000 and smaller than 2,500,000 bytes, converted to 48 kHz mono. Each three-second window starts one 10 ms frame before RMS first reaches 10% of the maximum frame RMS, subject to file boundaries. Speech peaks at −25.3 dBFS. Each trial has a two-second lead and a one-second tail.
- **Noise** · We alternated [MS-SNSD](https://github.com/microsoft/MS-SNSD) Typing_1 and Typing_2, used CafeTeria_1, and synthesized white and low-frequency noise. SNR was +10 dB during speech. Quiet speech was 10 dB lower with typing unchanged.
- **Execution** · Tests ran on macOS on Apple M4 with x86-64 (Rosetta) and arm64 plug-ins. Fresh instances received identical left and right signals in 480-sample blocks. We maximized correlation within eight samples of the 48 kHz alignment anchors shown in the table. Alt reported 40 ms and measured 70.06 ms.
- **Interpretation** · SI-SDR compares the energy projected onto clean speech with residual energy. A numerical floor puts identical clean input near 120 dB, and a scaled copy can exceed it. EQ and compression deliberately change the waveform. These measurements cover the tested settings and cannot establish listener preference.
