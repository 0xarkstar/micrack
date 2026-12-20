"""Inspect the shipped binaries on a non-Windows build machine."""

from pathlib import Path
import re
import struct
import subprocess
import sys
import zipfile


def check(condition, message):
    if not condition:
        raise ValueError(message)


def pe(data, dll, main=False):
    offset = struct.unpack_from("<I", data, 60)[0]
    check(data[:2] == b"MZ" and data[offset:offset+4] == b"PE\0\0", "Missing PE signature")
    machine, = struct.unpack_from("<H", data, offset + 4)
    flags, = struct.unpack_from("<H", data, offset + 22)
    magic, = struct.unpack_from("<H", data, offset + 24)
    check(machine == 0x8664 and magic == 0x20B, "Expected 64-bit x86 PE32+")
    check(bool(flags & 0x2000) == dll, "Wrong DLL flag")
    if not dll:
        subsystem, = struct.unpack_from("<H", data, offset + 24 + 68)
        check(subsystem == 2, "Expected a Windows GUI application")
    if main:
        for label in ("마이크에 적용", "마이크 등록", "입력", "효과 순서", "설정 열기", "시작", "VST3 폴더", "헤드폰 모니터링", "듣기 음량",
                      "음성 체인 불러오기", "게임용 불러오기", "PC방용 불러오기", "예상 듣기 지연"):
            check(label.encode("utf-16-le") in data, f"Missing resource {label}")


app, effect, modern = "MicRack.exe", "MicRack-LowCut.dll", "MicRack-Gain.vst3"
setup = "MicRackSetup.exe"
license_name = "VST3-LICENSE.txt"
effects_only = sys.argv[2:] == ["--effects"]
documents = ["EFFECTS.md", "EFFECTS.en.md", "LICENSE"]
rn_license = "RNNOISE-LICENSE.txt"
documents.append(rn_license)
effects = ["Limit", "Clean", "Gate", "Tune", "Echo", "Space", "RNNoise"]
binaries = [f"MicRack-{fx}.{suffix}" for fx in effects for suffix in ("dll", "vst3")]
if not effects_only:
    binaries += [effect, modern]
    documents += ["README.md", "README.en.md", "BENCHMARKS.md", "media/CREDITS.md",
                  "media/MicRack-ko.jpg", "media/MicRack-en.jpg"]
with zipfile.ZipFile(sys.argv[1]) as package:
    wanted = [*binaries, *documents, license_name]
    if not effects_only:
        wanted.extend([app, setup])
    check(sorted(package.namelist()) == sorted(wanted), "Unexpected package contents")
    for name in wanted:
        path = Path(name) if name in documents else Path("build") / name
        if name == rn_license:
            path = Path("third_party/rnnoise") / name
            check((path.parent / "COPYING").read_bytes() in package.read(name), "Missing RNNoise license")
        check(package.read(name) == path.read_bytes(), f"Stale file {name}")
    if not effects_only:
        pe(package.read(app), False, main=True)
        installer = package.read(setup)
        pe(installer, False)
        apo = Path("build/MicRackAPO.dll").read_bytes()
        pe(apo, True)
        check(installer.count(apo) == 1, "APO missing from setup or stale")
        exports = subprocess.check_output(["objdump", "-p", "build/MicRackAPO.dll"], text=True)
        for symbol in ("DllGetClassObject", "DllCanUnloadNow"):
            check(symbol in exports, f"APO missing {symbol}")
        players = set()
        for readme, lang in (("README.md", "ko"), ("README.en.md", "en")):
            page = package.read(readme).decode("utf-8")
            # GitHub renders a video player for a bare attachment URL in its own paragraph.
            urls = re.findall(r"(?<=\n\n)https://github\.com/user-attachments/assets/[0-9a-f-]{36}(?=\n\n)", page)
            check(len(urls) == 1 and urls[0] not in players, f"Missing or duplicate inline video in {readme}")
            players.add(urls[0])
            cover = f"media/MicRack-{lang}.jpg"
            video = Path(f"media/MicRack-{lang}.mp4")
            check(f"]({cover})" in page and cover in wanted, f"Missing cover in {readme}")
            check(f"/main/{video.as_posix()})" in page and video.is_file(), f"Missing video in {readme}")
            with video.open("rb") as stream:
                check(stream.read(8)[4:] == b"ftyp", f"Invalid MP4 {lang}")
        print("PASS: x64 capture APO exports and exact embedded setup payload")
    for name in binaries:
        pe(package.read(name), True)
        exports = subprocess.check_output(["objdump", "-p", "build/" + name], text=True)
        symbols = ("GetPluginFactory", "InitDll", "ExitDll") if name.endswith(".vst3") else ("VSTPluginMain",)
        for symbol in symbols:
            check(symbol in exports, f"{name} missing entry point {symbol}")
    license_text = package.read(license_name)
    check(b"Steinberg" in license_text and license_text.strip().endswith(b"SOFTWARE."), "Incomplete license")
print(f"PASS: {sys.argv[1]}, {len(binaries)} x64 plug-ins, English/Korean documentation and licenses")
