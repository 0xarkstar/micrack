# MicRack Audio development driver

[한국어](README.md) · **English**

**This is an unsigned development build.** The setup tool exits before creating a device because `MicRack-driver-unsigned-x64.zip` lacks a signed `MicRackAudio.cat` catalog. It leaves Windows security settings unchanged. This ZIP is unsuitable for distribution as a regular Windows installer.

Headphone monitoring in MicRack works without this driver. If you already have VB-CABLE, follow the [app guide](https://github.com/0xarkstar/micrack/blob/main/README.en.md) to send audio to Discord or in-game voice chat.

## Package contents

- `MicRackAudio.sys` is a PortCls WaveRT driver for x64 editions of Windows 10 version 2004 or later and Windows 11.
- `MicRackAudio.inf` defines playback and recording endpoints for `Root\MicRackAudio`. Both use 48 kHz stereo 16-bit PCM.
- `MicRackAudioSetup.exe` is the setup tool for signed packages. It verifies the INF against the signed catalog and asks for confirmation before updating an existing device or registering a new one.

## Build and test on macOS

You’ll need Xcode Command Line Tools, Zig 0.16.0, Python 3, `curl`, LLVM 21 and LLD 21. Run this command from the root of the source repository.

```sh
make driver
```

The build downloads Windows SDK and WDK version 10.0.26100.6584 from Microsoft NuGet into `build/driver-lane` and checks their SHA-256 hashes. It cross-compiles for Windows x64 and writes `dist/MicRack-driver-unsigned-x64.zip` without signing or installing the driver.

Checks on macOS covered the audio transport logic, binary structure, kernel imports and audio formats in the INF. InfVerif, Driver Verifier and actual playback and recording on Windows are still untested. See [Microsoft’s driver signing guidance](https://learn.microsoft.com/en-us/windows-hardware/drivers/dashboard/driver-signing-offerings) for testing and distribution requirements.

## Open source and signing

You can sign distributed binaries while publishing the source under MIT. Keep private keys outside the repository and distribution archives.

1. For the app and plug-ins, use a code signing certificate and Windows SDK [SignTool](https://learn.microsoft.com/en-us/windows/win32/seccrypto/using-signtool-to-sign-a-file) to sign with Authenticode, timestamp and verify the binaries. A kernel driver also requires a separate signing process.
2. Check your Microsoft hardware developer account and [certificate requirements](https://learn.microsoft.com/en-us/windows-hardware/drivers/dashboard/code-signing-reqs). For general distribution, run the HLK tests on the target Windows versions and [submit the results and package to Partner Center](https://learn.microsoft.com/en-us/windows-hardware/drivers/dashboard/create-a-new-hardware-submission) for Microsoft signing. Attestation signing is for testing.
3. Test installation, removal, headset disconnection, reconnection, latency and voice chat input on a separate Windows computer with the returned package. The current build has yet to complete this process.

## Install only with a signed package

1. Place the SYS, INF and CAT files returned by Microsoft alongside the setup tool. Run `MicRackAudioSetup.exe` as administrator and confirm the installation or update.
2. Restart Windows if prompted. In MicRack, press **새로 고침** (Refresh) and select **MicRack 가상 마이크** (MicRack virtual microphone) under **송출** (Output).
3. Select **Microphone (MicRack Audio)** as the input in Discord or your game. To remove the device, select MicRack Audio under **Sound, video and game controllers** in Windows Device Manager.

## License

The driver and setup tool source code are available under the [MIT License](https://github.com/0xarkstar/micrack/blob/main/LICENSE). The driver ZIP includes a copy in `LICENSE`.
