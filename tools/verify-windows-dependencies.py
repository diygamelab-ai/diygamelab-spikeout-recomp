#!/usr/bin/env python3
"""Verify a Windows x64 release using llvm-readobj on the build machine."""
import re
import subprocess
import sys

# DLLs provided by Windows 10 and 11. A new import requires reviewing the
# supported Windows versions before adding it here.
SYSTEM_DLLS = frozenset("""
advapi32 bcrypt cabinet cfgmgr32 combase comctl32 comdlg32 crypt32 dbghelp
dinput8 dwmapi dxgi gdi32 hid imm32 iphlpapi kernel32 msvcrt ncrypt normaliz ntdll
ole32 oleaut32 powrprof psapi rpcrt4 secur32 setupapi shell32 shlwapi user32
userenv ucrtbase uuid version winhttp wininet winmm ws2_32 wtsapi32
""".split())


def verify(tool, executable, kind=None):
    encoder = kind == "--encoder"
    if kind and not encoder:
        raise ValueError("Expected --encoder")
    report = subprocess.run(
        [tool, "--file-header", "--coff-imports", "--coff-resources", executable],
        check=True, capture_output=True, text=True,
    ).stdout
    if "Machine: IMAGE_FILE_MACHINE_AMD64" not in report:
        raise ValueError("Expected a Windows x64 executable")
    if not encoder and not re.search(r"Type: (?:RT_)?GROUP_ICON\b", report):
        raise ValueError("The executable has no Explorer icon")
    imports = set(re.findall(r"^\s*Name: ([^\s]+\.dll)\s*$", report, re.I | re.M))
    if not imports:
        raise ValueError("No Windows DLL imports found")
    system_dlls = SYSTEM_DLLS | {"avicap32", "avrt"} if encoder else SYSTEM_DLLS
    unexpected = {
        name for name in imports
        if name.lower().removesuffix(".dll") not in system_dlls
        and not name.lower().startswith("api-ms-win-crt-")
    }
    if unexpected:
        raise ValueError("Non-system DLL imports: " + ", ".join(sorted(unexpected)))
    print(f"Windows x64 DLL imports ({executable}): " + ", ".join(sorted(imports)))


if __name__ == "__main__":
    try:
        verify(*sys.argv[1:])
    except (TypeError, ValueError, subprocess.CalledProcessError) as error:
        sys.exit(f"Windows package verification failed: {error}")
