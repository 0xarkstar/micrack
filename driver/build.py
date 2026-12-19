"""Cross-build the unsigned WaveRT development kit using Microsoft's WDK."""

from hashlib import sha256
from pathlib import Path
from shutil import which
import subprocess
from zipfile import ZipFile, ZIP_DEFLATED

ROOT = Path(__file__).resolve().parent.parent
BUILD = ROOT / "build" / "driver-lane"
KIT = "10.0.26100.0"
VERSION = "10.0.26100.6584"
PACKAGES = {
    "microsoft.windows.wdk.x64": "c393d03dfb640b5c92f546b32f6770ef68cd3aaf691956e7d66d8e2c28a1b55e",
    "microsoft.windows.sdk.cpp": "5d31b38205bdd9ac761b4cb39fbbc6b7209b01c11194324afc674d7d119483a0",
}
HEADERS = f"c/Include/{KIT}"
LIBS = f"c/Lib/{KIT}/km/x64"


def tool(name, formula="llvm@21"):
    found = which(name)
    if found:
        return found
    for root in ["/opt/homebrew/opt", "/usr/local/opt"]:
        candidate = Path(root, formula, "bin", name)
        if candidate.is_file():
            return str(candidate)
    raise SystemExit(f"{name} is required for the driver build")


def sdk():
    for package, digest in PACKAGES.items():
        path = BUILD / f"{package}.nupkg"
        if not path.is_file():
            url = f"https://api.nuget.org/v3-flatcontainer/{package}/{VERSION}/{package}.{VERSION}.nupkg"
            temp = path.with_suffix(".part")
            subprocess.run(["curl", "-fsSL", "--retry", "2", url, "-o", temp], check=True)
            temp.replace(path)
        checksum = sha256()
        with path.open("rb") as source:
            for chunk in iter(lambda: source.read(1024 * 1024), b""):
                checksum.update(chunk)
        if checksum.hexdigest() != digest:
            raise ValueError(f"Toolchain package mismatch: {path}")
        with ZipFile(path) as archive:
            for name in archive.namelist():
                if name.startswith((f"{HEADERS}/km/", f"{HEADERS}/shared/", f"{HEADERS}/ucrt/", f"{LIBS}/")):
                    archive.extract(name, BUILD)


def build():
    compiler = tool("clang-cl")
    linker = tool("lld-link", "lld@21")
    sdk()
    includes = ["/imsvc" + HEADERS + "/" + part for part in ("km", "km/crt", "shared", "ucrt")]
    subprocess.run([compiler, "--target=x86_64-pc-windows-msvc", "/nologo", "/c",
                    "/O2", "/GS", "/GR-", "/Zl", "/std:c++17", "/W4", "/WX",
                    "/clang:-ffreestanding", "/D_AMD64_", "/D_WIN64", "/D_KERNEL_MODE",
                    "/DNTDDI_VERSION=0x0A000008", "/D_WIN32_WINNT=0x0A00", *includes,
                    "/Fomicrack.obj", "../../driver/micrack.cpp"], cwd=BUILD, check=True)
    subprocess.run([linker, "/nologo", "/driver", "/subsystem:native,10.00", "/machine:x64",
                    "/entry:GsDriverEntry", "/nodefaultlib", "/release", "/dynamicbase",
                    "/nxcompat", "/out:MicRackAudio.sys", "/libpath:" + LIBS, "micrack.obj",
                    "bufferoverflowfastfailk.lib", "ntoskrnl.lib", "portcls.lib", "ksguid.lib"],
                   cwd=BUILD, check=True)
    subprocess.run(["python3", "tests/check_driver.py", tool("llvm-readobj")], cwd=ROOT, check=True)
    bundle = ROOT / "dist" / "MicRack-driver-unsigned-x64.zip"
    with ZipFile(bundle, "w", ZIP_DEFLATED) as archive:
        for name in ["MicRackAudio.sys", "MicRackAudioSetup.exe"]:
            archive.write(BUILD / name, name)
        inf = (ROOT / "driver/MicRackAudio.inf").read_text(encoding="ascii")
        archive.writestr("MicRackAudio.inf", inf.replace("\n", "\r\n").encode("ascii"))
        archive.write(ROOT / "driver/README.md", "README.md")
        archive.write(ROOT / "driver/README.en.md", "README.en.md")
        archive.write(ROOT / "LICENSE", "LICENSE")
    with ZipFile(bundle) as archive:
        if (archive.testzip() or len(archive.filelist) != 6
                or archive.read("README.md") != (ROOT / "driver/README.md").read_bytes()
                or archive.read("README.en.md") != (ROOT / "driver/README.en.md").read_bytes()
                or archive.read("LICENSE") != (ROOT / "LICENSE").read_bytes()):
            raise ValueError("Invalid driver bundle")
    print(f"Unsigned development build: {bundle}")


if __name__ == "__main__":
    BUILD.mkdir(parents=True, exist_ok=True)
    build()
