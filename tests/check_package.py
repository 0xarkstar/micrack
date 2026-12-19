"""Inspect the shipped binaries on a non-Windows build machine."""

from pathlib import Path
import struct
import subprocess
import sys
import zipfile


def check(condition, message):
    if not condition:
        raise ValueError(message)


def pe(data, dll):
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
        for label in ("입력", "효과 순서", "설정 열기", "시작", "VST3 폴더", "헤드폰 모니터링", "듣기 음량",
                      "음성 체인 불러오기", "게임용 불러오기", "PC방용 불러오기", "예상 듣기 지연"):
            check(label.encode("utf-16-le") in data, f"Missing resource {label}")


app, effect, modern = "MicRack.exe", "MicRack-LowCut.dll", "MicRack-Gain.vst3"
license_name = "VST3-LICENSE.txt"
effects_only = sys.argv[2:] == ["--effects"]
documents = ["EFFECTS.md", "EFFECTS.en.md", "LICENSE"]
effects = ["Limit", "Clean", "Gate", "Tune", "Echo", "Space"]
binaries = [f"MicRack-{fx}.{suffix}" for fx in effects for suffix in ("dll", "vst3")]
if not effects_only:
    binaries += [effect, modern]
    documents += ["README.md", "README.en.md"]
with zipfile.ZipFile(sys.argv[1]) as package:
    wanted = [*binaries, *documents, license_name]
    if not effects_only:
        wanted.append(app)
    check(sorted(package.namelist()) == sorted(wanted), "Unexpected package contents")
    for name in wanted:
        path = Path(name) if name in documents else Path("build") / name
        check(package.read(name) == path.read_bytes(), f"Stale file {name}")
    if not effects_only:
        pe(package.read(app), False)
    for name in binaries:
        pe(package.read(name), True)
        exports = subprocess.check_output(["objdump", "-p", "build/" + name], text=True)
        symbols = ("GetPluginFactory", "InitDll", "ExitDll") if name.endswith(".vst3") else ("VSTPluginMain",)
        for symbol in symbols:
            check(symbol in exports, f"{name} missing entry point {symbol}")
    license_text = package.read(license_name)
    check(b"Steinberg" in license_text and license_text.strip().endswith(b"SOFTWARE."), "Incomplete license")
print(f"PASS: {sys.argv[1]}, {len(binaries)} x64 plug-ins, English/Korean documentation and licenses")
