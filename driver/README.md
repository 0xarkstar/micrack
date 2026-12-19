# MicRack Audio 개발용 드라이버

**서명되지 않은 개발 산출물입니다.** 일반 Windows용 설치본으로 배포할 수 없습니다. 이 ZIP에는 서명된 `MicRackAudio.cat` 파일이 없으므로 설치 도구가 장치를 만들기 전에 종료합니다. Windows 보안 설정을 바꾸지 않습니다.

## 구성

- `MicRackAudio.sys`는 Windows 10 버전 2004 이상 및 Windows 11 x64용 PortCls WaveRT 드라이버입니다.
- `MicRackAudio.inf`는 `Root\MicRackAudio`의 재생·녹음 단자를 연결합니다. 양쪽 모두 48 kHz 스테레오 PCM 16비트입니다.
- `MicRackAudioSetup.exe`는 서명된 패키지용 설치 도구입니다. INF와 카탈로그 서명을 검사하고, 설치 동의를 받은 뒤 기존 장치가 있으면 갱신하고 없으면 등록합니다.

## 배포 준비 상태

이 빌드는 macOS에서 Windows SDK·WDK 10.0.26100.6584와 LLVM 21로 교차 컴파일했습니다. 전송 알고리즘, 파일 구조, 가져온 커널 함수, INF 오디오 형식만 검사했습니다. Windows에서 InfVerif, Driver Verifier와 실제 재생·캡처 검증은 남아 있습니다. 테스트와 정식 배포에 필요한 서명은 [Microsoft 드라이버 서명 안내](https://learn.microsoft.com/en-us/windows-hardware/drivers/dashboard/driver-signing-offerings)를 참고하세요.

서명된 패키지에서는 Microsoft가 반환한 SYS·INF·CAT 파일을 설치 도구와 같은 폴더에 두고 설치 도구를 관리자 권한으로 실행합니다. 설치 후 MicRack에서 **MicRack 가상 마이크**를 송출 장치로, 통화 앱에서는 **마이크 (MicRack Audio)**를 입력 장치로 선택합니다. 장치는 Windows 장치 관리자의 사운드 컨트롤러에서 제거할 수 있습니다.

소스에서 `make driver`를 실행하면 Microsoft NuGet에서 고정된 버전의 공식 WDK·SDK를 프로젝트 빌드 디렉터리로 받아 파일 해시를 검사하고 빌드합니다. 이 과정은 드라이버를 설치하거나 서명하지 않습니다.
