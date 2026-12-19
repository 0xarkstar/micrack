# MicRack Audio 개발용 드라이버

**한국어** · [English](README.en.md)

**서명되지 않은 개발용 드라이버입니다.** `MicRack-driver-unsigned-x64.zip`에는 서명된 `MicRackAudio.cat`이 없어 설치 도구가 장치를 만들기 전에 종료합니다. Windows 보안 설정은 변경하지 않습니다. 일반 Windows용 설치본으로 배포할 수 없습니다.

MicRack에서 헤드폰으로만 들을 때는 이 드라이버가 필요 없습니다. 이미 VB-CABLE이 있다면 [앱 사용법](https://github.com/0xarkstar/micrack/blob/main/README.md)에 따라 디스코드나 게임 음성 채팅으로 소리를 보낼 수 있습니다.

## 구성

- `MicRackAudio.sys`는 Windows 10 버전 2004 이상과 Windows 11의 x64 환경을 위한 PortCls WaveRT 드라이버입니다.
- `MicRackAudio.inf`는 `Root\MicRackAudio`의 재생·녹음 단자를 정의합니다. 양쪽 모두 48 kHz 스테레오 16비트 PCM을 사용합니다.
- `MicRackAudioSetup.exe`는 서명된 패키지용 설치 도구입니다. INF와 카탈로그 서명을 확인하고 설치 동의를 받은 뒤 기존 장치를 갱신하거나 새 장치를 등록합니다.

## macOS에서 빌드와 검사

Xcode 명령줄 도구, Zig 0.16.0, Python 3, `curl`, LLVM 21과 LLD 21이 필요합니다. 소스 저장소의 최상위 폴더에서 다음 명령을 실행하세요.

```sh
make driver
```

빌드 도구는 Microsoft NuGet에서 Windows SDK·WDK 10.0.26100.6584를 `build/driver-lane`에 받아 SHA-256 해시를 확인합니다. Windows x64용으로 교차 컴파일한 결과는 `dist/MicRack-driver-unsigned-x64.zip`에 담깁니다. 빌드 과정에서 드라이버를 설치하거나 서명하지 않습니다.

macOS에서 오디오 전송 로직, 바이너리 구조, 가져온 커널 함수와 INF의 오디오 형식을 검사했습니다. Windows에서 InfVerif, Driver Verifier 및 실제 재생·녹음 검증은 아직 진행하지 않았습니다. 테스트와 배포에 필요한 서명은 [Microsoft 드라이버 서명 안내](https://learn.microsoft.com/en-us/windows-hardware/drivers/dashboard/driver-signing-offerings)를 참고하세요.

## 공개 소스와 배포 서명

소스는 MIT로 공개한 채로 배포 파일에 서명할 수 있습니다. 개인 키는 저장소와 배포 ZIP 밖에서 보호하세요.

1. 앱과 플러그인에는 코드 서명 인증서와 Windows SDK의 [SignTool](https://learn.microsoft.com/en-us/windows/win32/seccrypto/using-signtool-to-sign-a-file)로 Authenticode 서명과 타임스탬프를 적용한 뒤 검증합니다. 이 절차만으로 커널 드라이버 설치가 허용되지는 않습니다.
2. 자체 가상 장치는 Microsoft 하드웨어 개발자 계정과 [인증서 요건](https://learn.microsoft.com/en-us/windows-hardware/drivers/dashboard/code-signing-reqs)을 확인하세요. 일반 배포에는 대상 Windows에서 HLK를 실행하고 결과와 패키지를 [Partner Center에 제출](https://learn.microsoft.com/en-us/windows-hardware/drivers/dashboard/create-a-new-hardware-submission)해 Microsoft 서명을 받는 경로를 권합니다. Attestation 서명은 테스트용입니다.
3. 반환된 서명본을 별도 Windows 기기에서 설치·제거하고 헤드셋 연결 해제, 다시 연결, 지연과 음성 채팅 입력까지 확인합니다. 현재 빌드는 이 과정을 거치지 않았습니다.

## 서명된 패키지가 있을 때만 설치하기

1. Microsoft가 반환한 SYS·INF·CAT 파일을 설치 도구와 같은 폴더에 둡니다. `MicRackAudioSetup.exe`를 관리자 권한으로 실행하고 설치 또는 업데이트를 승인합니다.
2. 다시 시작하라는 메시지가 나오면 Windows를 다시 시작합니다. MicRack에서 **새로 고침**을 누르고 **송출**에서 **MicRack 가상 마이크**를 선택합니다.
3. 디스코드나 게임의 입력을 **마이크 (MicRack Audio)**로 설정합니다. 장치를 제거하려면 Windows 장치 관리자의 **사운드, 비디오 및 게임 컨트롤러**에서 MicRack Audio를 선택합니다.

## 라이선스

드라이버와 설치 도구의 소스에는 [MIT 라이선스](https://github.com/0xarkstar/micrack/blob/main/LICENSE)가 적용됩니다. 드라이버 ZIP에도 `LICENSE`가 들어 있습니다.
