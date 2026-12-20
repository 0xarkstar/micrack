# MicRack

**한국어** · [English](README.en.md) · [효과 설정](EFFECTS.md) · [성능 비교](BENCHMARKS.md)

헤드셋 마이크로 말하면서 키보드 소리를 줄이고, 내 목소리가 어떻게 들리는지 바로 확인하세요. **Windows 10·11 x64**에서 별도 오디오 인터페이스 없이 쓸 수 있습니다. 디스코드와 게임에서는 쓰던 마이크를 그대로 선택합니다.

**[Windows 앱 다운로드](https://github.com/0xarkstar/micrack/releases/download/v0.2.0-preview.1/MicRack-win-x64.zip)** · [VST2·VST3 효과 7종만 받기](https://github.com/0xarkstar/micrack/releases/download/v0.2.0-preview.1/MicRack-FX-win-x64.zip)

> 서명 전 개발판입니다. Windows 실기기 등록과 게임·통화 앱에서의 동작은 아직 검증하지 못했습니다. 먼저 마이크를 등록하지 않고 헤드폰으로 들어 보세요.

## 같은 말, 같은 키보드 소리

소리를 켜고 **1.5초의 원음**과 **6초의 PC방용 처리음**을 비교하세요. 같은 한국어 녹음에 타건음을 섞어 목소리 크기를 맞췄습니다. 실제 PC방에서 녹음한 영상은 아닙니다.

https://github.com/user-attachments/assets/ccabbd2a-94eb-44d2-8f7f-4894fb79dea8

[26초 영상 내려받기](https://github.com/0xarkstar/micrack/raw/refs/heads/main/media/MicRack-ko.mp4) · [표지](media/MicRack-ko.jpg) · [음원과 편집 방법](media/CREDITS.md)

## 처음 사용하기

1. 앱 ZIP **전체**를 한 폴더에 풀고 `MicRack.exe`를 엽니다. `MicRackSetup.exe`는 앱이 필요할 때 실행합니다. RNNoise와 모델도 들어 있습니다.
2. **입력**에서 헤드셋 마이크를 고르고 **마이크에 적용**을 해제한 상태에서 **PC방용 불러오기**를 누릅니다.
3. 헤드폰 음량을 낮춘 뒤 **헤드폰 모니터링 → 기기**에서 헤드폰을 고르고 **효과음 듣기 → 시작**을 누릅니다.
4. 타이핑하면서 **원음 듣기**와 **효과음 듣기**를 번갈아 선택합니다. **듣기 음량**은 내 헤드폰에만, **출력 조절**은 최종 출력에도 적용됩니다.

| 상황 | 불러올 프리셋 | 기본 효과 | 추가 지연¹ |
|---|---|---|---:|
| 내 목소리를 빠르게 듣고 싶을 때 | 게임용 | Gate → Limit | 0 ms |
| 키보드 소리가 말에 섞일 때 | PC방용 | Limit → RNNoise → Gate → Limit | 30 ms |
| 일정한 바람 소리나 잡음이 들릴 때 | 음성 체인 | Limit → Clean → Gate → Limit | 10.7 ms |

¹ 48 kHz에서 효과가 추가하는 고정 지연입니다. 마이크, Windows, 헤드폰과 네트워크 지연은 별도입니다. PC방용도 옆 사람의 말소리까지 구분하지는 못합니다.

작은 목소리의 첫 음절이 약하면 목록에서 **RNNoise → 설정 열기**를 누르고 `VAD`를 0.60에서 0.40 쪽으로 낮춰 보세요. 말끝이 잘리면 `Hold`를 늘립니다. [플러그인별 조절 방법](EFFECTS.md)

## 디스코드와 게임에 적용하기

- **처음 한 번** · 미리듣기를 **중지**하고 Windows에서 해당 마이크의 **오디오 향상 기능**을 켭니다. **마이크 등록**을 누르고 관리자 확인 창에서 기기와 계정을 확인합니다. 새 마이크는 따로 등록합니다.
- **사용할 때** · **마이크에 적용**을 체크하고 프리셋을 불러온 뒤 **시작**합니다. MicRack을 켜 두고 디스코드나 게임에서 **같은 마이크**를 고릅니다. 헤드폰 모니터링은 꺼도 됩니다.
- **확인할 때** · 상대에게 말하기 전 앱의 마이크 테스트로 확인합니다. **마이크 APO 처리 확인**은 한 개 이상의 입력 스트림에서 동작했다는 뜻입니다. **APO 대기 중**에는 원음이 전달될 수 있습니다. 변경이 반영되지 않으면 마이크를 쓰던 앱을 다시 열고, 필요하면 Windows를 재시작하세요.

**중지하거나 종료하면 원음으로 돌아갑니다.** 음소거가 필요하면 마이크 자체를 끄세요. 등록은 남습니다. 제거할 때는 **중지 → 해당 마이크 선택 → 등록 해제** 후 폴더를 삭제합니다.

<details>
<summary>기존 설치, PC방 권한, 등록 충돌</summary>

- 구버전에서 등록한 마이크는 **이전 앱에서 모두 등록 해제**한 다음 새 폴더의 앱으로 다시 등록하세요. 이전 APO는 새 RNNoise 프리셋을 처리하지 못합니다.
- Windows 마이크의 스트림 효과(SFX APO)를 사용합니다. 가상 마이크나 커널 드라이버는 설치하지 않습니다. 기존 Equalizer APO 등과 충돌하면 덮어쓰지 않고 멈춥니다.
- 권한이나 보안 정책에 따라 등록 또는 서명되지 않은 APO 로딩이 차단될 수 있습니다. 매장에서 관리자 승인을 받을 수 없으면 등록 없이 미리듣기를 사용하세요.
- 같은 마이크를 쓰는 다른 앱에도 효과가 전달될 수 있습니다. RAW·독점 모드 등 Windows 효과를 우회하는 앱에는 적용되지 않습니다.

</details>

<details>
<summary>외부 VST 추가와 모니터링</summary>

**중지 → VST 파일**에서 Windows x64용 VST2 DLL 또는 단일 VST3 파일을 고릅니다. 폴더형은 **VST3 폴더**에서 `.vst3` 폴더를 선택합니다. 위에서 아래 순서로 처리합니다. 신뢰하는 모노·스테레오 오디오 효과만 사용하세요. 가상 악기와 MIDI는 지원하지 않습니다.

프리셋은 APO에서 직접 처리합니다. VST를 하나라도 수동으로 추가하면 앱이 전체 목록을 처리합니다. 이를 마이크에 적용하려면 WASAPI RAW 입력이 필요하며 48 kHz 전송 큐에 10 ms의 여유분이 있습니다. RAW 미지원 기기에서는 내장 프리셋을 적용할 수 있습니다. 외부 VST 시험과 원음 비교는 **마이크에 적용**을 끈 상태에서 가능합니다.

</details>

<details>
<summary>소스 빌드, 테스트와 라이선스</summary>

GitHub의 **Code → Download ZIP**은 소스입니다. Windows에서 [Zig 0.16.0](https://ziglang.org/download/)을 준비하고 프로젝트 폴더에서 `build.cmd`를 실행하세요. 결과는 `build`에 생성됩니다. 효과만 빌드할 때는 `plugins\build.cmd`를 사용합니다. 기기 등록 없이 COM 연결을 확인하려면 `build\apo_windows.exe build\MicRackAPO.dll`을 실행합니다.

macOS에서는 Xcode 명령줄 도구, Zig 0.16.0, Python 3, zip과 unzip으로 `make -j 3 all`을 실행합니다. 신호 처리, APO·VST 출력 일치, 모니터링과 등록 로직을 검사하고 Windows ZIP 두 개를 만듭니다.

MicRack 자체 코드는 [MIT](LICENSE), [Xiph RNNoise](https://github.com/0xarkstar/micrack/tree/main/third_party/rnnoise)와 가중치는 BSD-3-Clause입니다. 바이너리와 함께 `LICENSE`, `RNNOISE-LICENSE.txt`, `VST3-LICENSE.txt`를 유지하세요. [영상 라이선스](media/CREDITS.md)는 별도입니다.

</details>
