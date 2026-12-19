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
        for label in ("입력", "효과 순서", "설정 열기", "시작", "VST3 폴더", "헤드폰 모니터링", "듣기 음량"):
            check(label.encode("utf-16-le") in data, f"Missing resource {label}")


app, effect, modern = "MicRack.exe", "MicRack-LowCut.dll", "MicRack-Gain.vst3"
license_name = "VST3-LICENSE.txt"
with zipfile.ZipFile(sys.argv[1]) as package:
    check(sorted(package.namelist()) == sorted([app, effect, modern, license_name, "README.md", "LICENSE"]),
          "Expected app, examples, README, MicRack and VST3 licenses")
    for name in package.namelist():
        path = Path(name) if name in ("README.md", "LICENSE") else Path("build") / name
        check(package.read(name) == path.read_bytes(), f"Stale file {name}")
    pe(package.read(app), False)
    pe(package.read(effect), True)
    pe(package.read(modern), True)
    license_text = package.read(license_name)
    check(b"Steinberg" in license_text and license_text.strip().endswith(b"SOFTWARE."), "Incomplete license")

exports = subprocess.check_output(["objdump", "-p", "build/" + effect], text=True)
check("VSTPluginMain" in exports, "Plugin entry missing")
exports = subprocess.check_output(["objdump", "-p", "build/" + modern], text=True)
for symbol in ("GetPluginFactory", "InitDll", "ExitDll"):
    check(symbol in exports, f"VST3 entry missing {symbol}")
print("PASS: ZIP, Korean GUI and monitoring, x64 VST2 / VST3 entry points and VST3 license")
