#!/usr/bin/env python3
"""Check the shipped DIY Game Lab icon resources before creating an archive."""

from collections import Counter
from hashlib import sha256
import json
from pathlib import Path
import plistlib
import struct
import sys


ICON_DIR = Path(__file__).resolve().parents[1] / "assets" / "icon"


def expected_icons():
    manifest = json.loads((ICON_DIR / "diygamelab-icons.json").read_text(encoding="utf-8"))
    icons = {}
    for name in ("diygamelab.png", "diygamelab.ico", "diygamelab.icns"):
        data = (ICON_DIR / name).read_bytes()
        if sha256(data).hexdigest() != manifest[name]:
            raise ValueError(f"{name} changed. Regenerate the icons with tools/make-icons.py.")
        icons[name] = data
    return icons


def check_runtime_png(executable, png):
    if png not in executable:
        raise ValueError("The executable does not embed the DIY Game Lab window icon.")


class PEIcons:
    """Read the PE resource directory that Windows uses to select the EXE icon."""

    def __init__(self, exe):
        self.exe = exe
        header = struct.unpack_from("<I", exe, 0x3C)[0]
        if exe[:2] != b"MZ" or exe[header:header + 4] != b"PE\0\0":
            raise ValueError("Invalid Windows executable.")
        section_count = struct.unpack_from("<H", exe, header + 6)[0]
        optional_size = struct.unpack_from("<H", exe, header + 20)[0]
        optional = header + 24
        if struct.unpack_from("<H", exe, optional)[0] != 0x20B or optional_size < 136:
            raise ValueError("Expected a PE32+ executable with a resource directory.")
        rva, size = struct.unpack_from("<II", exe, optional + 112 + 2 * 8)
        first_section = optional + optional_size
        self.sections = [
            struct.unpack_from("<III", exe, first_section + i * 40 + 12)
            for i in range(section_count)
        ]
        self.base = self.file_offset(rva, size)
        self.size = size

    def file_offset(self, rva, size):
        for section_rva, raw_size, raw_offset in self.sections:
            offset = rva - section_rva
            if 0 <= offset and offset + size <= raw_size and raw_offset + offset + size <= len(self.exe):
                return raw_offset + offset
        raise ValueError("Invalid PE resource address.")

    def relative_offset(self, relative, size):
        if relative + size > self.size:
            raise ValueError("Truncated PE resource directory.")
        return self.base + relative

    def entries(self, directory):
        header = self.relative_offset(directory, 16)
        named, numbered = struct.unpack_from("<HH", self.exe, header + 12)
        count = named + numbered
        entries = self.relative_offset(directory + 16, 8 * count)
        for i in range(count):
            name, offset = struct.unpack_from("<II", self.exe, entries + 8 * i)
            yield name, offset & 0x7FFFFFFF, bool(offset & 0x80000000)

    def resources(self, resource_type):
        result = {}
        for kind, table, directory in self.entries(0):
            if kind != resource_type or not directory:
                continue
            for name, languages, named_directory in self.entries(table):
                if not named_directory:
                    raise ValueError("An icon resource has no language directory.")
                for language, entry, language_directory in self.entries(languages):
                    if language_directory:
                        raise ValueError("An icon resource has an invalid language entry.")
                    rva, size = struct.unpack_from("<II", self.exe, self.relative_offset(entry, 16))
                    offset = self.file_offset(rva, size)
                    result[name, language] = self.exe[offset:offset + size]
        return result


def check_explorer_icon(exe, ico):
    directory = PEIcons(exe)
    images = directory.resources(3)   # RT_ICON
    groups = directory.resources(14) # RT_GROUP_ICON
    if len({group for group, _ in groups}) != 1:
        raise ValueError("The EXE must contain exactly one Explorer icon group.")

    count = struct.unpack_from("<H", ico, 4)[0]
    expected = Counter()
    for i in range(count):
        entry = 6 + i * 16
        size, offset = struct.unpack_from("<II", ico, entry + 8)
        expected[ico[entry:entry + 2], ico[offset:offset + size]] += 1

    used = set()
    for (_, language), group in groups.items():
        if len(group) != 6 + 14 * count or struct.unpack_from("<HHH", group) != (0, 1, count):
            raise ValueError("The Explorer icon group has incorrect dimensions or image count.")
        actual = Counter()
        for i in range(count):
            entry = 6 + i * 14
            size, image_id = struct.unpack_from("<IH", group, entry + 8)
            key = image_id, language
            image = images.get(key)
            if image is None or len(image) != size:
                raise ValueError("The Explorer icon references a missing or truncated image.")
            used.add(key)
            actual[group[entry:entry + 2], image] += 1
        if actual != expected:
            raise ValueError("The Explorer icon images do not match the DIY Game Lab ICO.")
    if used != images.keys():
        raise ValueError("The EXE contains additional icon images outside the DIY Game Lab group.")


def check_mac_icon(data):
    if data[:4] != b"icns" or struct.unpack_from(">I", data, 4)[0] != len(data):
        raise ValueError("Invalid macOS ICNS header.")
    types = {}
    offset = 8
    while offset < len(data):
        kind, size = struct.unpack_from(">4sI", data, offset)
        if size < 8 or offset + size > len(data) or kind in types:
            raise ValueError("Invalid macOS ICNS image directory.")
        types[kind] = data[offset + 8:offset + size]
        offset += size
    for kind in (b"ic04", b"ic05"):
        if not types.get(kind, b"").startswith(b"ARGB"):
            raise ValueError("The Finder icon is missing a native 16px or 32px representation.")
    png_sizes = {b"ic11": 32, b"ic12": 64, b"ic07": 128, b"ic08": 256,
                 b"ic09": 512, b"ic10": 1024, b"ic13": 256, b"ic14": 512}
    for kind, dimension in png_sizes.items():
        image = types.get(kind, b"")
        if (len(image) < 24 or not image.startswith(b"\x89PNG\r\n\x1a\n") or
                struct.unpack_from(">II", image, 16) != (dimension, dimension)):
            raise ValueError("The Finder icon is missing a Retina or larger representation.")


def verify(platform, path):
    icons = expected_icons()
    if platform == "macos":
        contents = path / "Contents"
        with (contents / "Info.plist").open("rb") as file:
            info = plistlib.load(file)
        expected_icon = icons["diygamelab.icns"]
        icon_name = "diygamelab-" + sha256(expected_icon).hexdigest()[:12]
        if info.get("CFBundleIconFile") != icon_name:
            raise ValueError("Info.plist does not select the DIY Game Lab Finder icon.")
        actual_icon = (contents / "Resources" / (icon_name + ".icns")).read_bytes()
        if actual_icon != expected_icon:
            raise ValueError("The app bundle Finder icon does not match the DIY Game Lab ICNS.")
        check_mac_icon(actual_icon)
        executable = contents / "MacOS" / info["CFBundleExecutable"]
    else:
        executable = path

    data = executable.read_bytes()
    check_runtime_png(data, icons["diygamelab.png"])
    if platform == "windows":
        check_explorer_icon(data, icons["diygamelab.ico"])
    if platform == "linux" and (path.parent / "spikeout.png").read_bytes() != icons["diygamelab.png"]:
        raise ValueError("The desktop icon does not match the DIY Game Lab PNG.")
    print(f"DIY Game Lab release icons verified for {platform}.")


if __name__ == "__main__":
    if len(sys.argv) != 3 or sys.argv[1] not in {"windows", "macos", "linux"}:
        sys.exit("Usage: verify-release-icons.py windows|macos|linux executable-or-app")
    try:
        verify(sys.argv[1], Path(sys.argv[2]))
    except (OSError, ValueError, KeyError, struct.error, plistlib.InvalidFileException) as error:
        sys.exit(f"Release icon verification failed: {error}")
