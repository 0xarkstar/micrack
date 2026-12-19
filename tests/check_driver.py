"""Validate the unsigned artifacts without registering a Windows device."""

from pathlib import Path
import re
import struct
import subprocess
import sys

work = Path("build/driver-lane")


def check(condition, message):
    if not condition:
        raise ValueError(message)


def inspect(file):
    return subprocess.check_output([sys.argv[1], "--file-headers", "--sections", "--coff-imports",
                                    str(work / file)], text=True)


driver = inspect("MicRackAudio.sys")
check("IMAGE_FILE_MACHINE_AMD64" in driver and "IMAGE_SUBSYSTEM_NATIVE" in driver, "Not an x64 driver")
check("IMAGE_DLL_CHARACTERISTICS_NX_COMPAT" in driver, "Missing NX compatibility")
for section in driver.split("Section {")[1:]:
    check(not ("IMAGE_SCN_MEM_EXECUTE" in section and "IMAGE_SCN_MEM_WRITE" in section),
          "Writable code in driver")
for symbol in ("PcInitializeAdapterDriver", "PcRegisterSubdevice", "PcRegisterPhysicalConnection",
               "ExAllocateTimer", "ExDeleteTimer"):
    check("Symbol: " + symbol in driver, f"Missing kernel import {symbol}")
imports = {lib.lower() for lib in re.findall(r"Name: (\S+\.(?:sys|exe|dll))", driver, re.I)}
check(imports == {"portcls.sys", "ntoskrnl.exe"}, f"Unexpected imports {imports}")
check(".CRT$XCU" not in inspect("micrack.obj"), "Kernel contains static constructors")

setup = inspect("MicRackAudioSetup.exe")
check("IMAGE_SUBSYSTEM_WINDOWS_GUI" in setup, "Missing installer")
for symbol in ("SetupVerifyInfFileW", "UpdateDriverForPlugAndPlayDevicesW", "SetupDiCallClassInstaller"):
    check(symbol in setup, f"Missing setup import {symbol}")

inf = Path("driver/MicRackAudio.inf").read_text(encoding="ascii")
for item in [r"Root\MicRackAudio", r"ServiceBinary=%13%\MicRackAudio.sys", "CatalogFile=MicRackAudio.cat",
             "AddInterface=%Render%,Wave", "AddInterface=%Capture%,Wave",
             "AddInterface=%Topology%,Topology", 'Device="MicRack Audio"']:
    check(item in inf, f"Missing INF directive {item}")
for pin, kind in enumerate(["Speaker", "Microphone"]):
    key = "HKR,EP\\" + str(pin) + ","
    check(key + "%Association%,,%" + kind + "%" in inf, f"Missing {kind}")
    raw = next(line for line in inf.splitlines() if line.startswith(key + "%OEMFormat%,"))
    data = bytes(int(s, 16) for s in raw.split(",")[4:])
    fmt = struct.unpack("<IIHHIIHHHHI16s", data)
    check(fmt[:-1] == (65, 40, 65534, 2, 48000, 192000, 4, 16, 22, 16, 3), "Bad format")
    check(fmt[-1].hex() == "0100000000001000800000aa00389b71", "Expected PCM")
print("PASS: x64 kernel, imports, setup verification path, INF render + capture PCM formats")
