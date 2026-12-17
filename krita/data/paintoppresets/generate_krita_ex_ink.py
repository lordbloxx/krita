# SPDX-License-Identifier: GPL-2.0-or-later
"""Build the EX Ink preset from Krita's bundled Basic-5 Size preset."""

import pathlib
import struct
import sys
import xml.etree.ElementTree as ET
import zlib

PNG_SIGNATURE = b"\x89PNG\r\n\x1a\n"
PRESET_HEADER = b"preset\0\0"
REPLACEMENTS = (
    ('name="b)_Basic-5_Size"', 'name="Krita EX Ink"'),
    ("0,0;0.35,0.1;1,1;", "0,0;0.2,0.13;0.5,0.45;0.8,0.8;1,1;"),
    ("0,0;0.0361991,0.266332;0.0678731,0.994975;1,1;",
     "0,0.35;0.25,0.65;0.60,0.92;1,1;"),
    ('diameter="40"', 'diameter="16"'),
)


def generate(source):
    if not source.startswith(PNG_SIGNATURE):
        raise ValueError("Source brush is not PNG-format KPP")

    output = bytearray(PNG_SIGNATURE)
    offset = len(PNG_SIGNATURE)
    changed = False
    while offset < len(source):
        size, kind = struct.unpack_from(">I4s", source, offset)
        end = offset + 8 + size
        payload = source[offset + 8:end]
        crc, = struct.unpack_from(">I", source, end)
        if crc != zlib.crc32(kind + payload):
            raise ValueError(f"Invalid PNG checksum at byte {offset}")
        offset = end + 4

        if kind == b"zTXt" and payload.startswith(PRESET_HEADER):
            if changed:
                raise ValueError("Duplicate KPP preset metadata")
            xml = zlib.decompress(payload[len(PRESET_HEADER):]).decode("utf-8")
            for old, new in REPLACEMENTS:
                if xml.count(old) != 1:
                    raise ValueError(f"Bundled brush data changed: expected exactly one {old!r}")
                xml = xml.replace(old, new)
            params = {param.attrib["name"]: param.text for param in ET.fromstring(xml)}
            if params["PressureSize"] != "true" or params["requiredBrushFile"]:
                raise ValueError("Expected a pressure-sensitive brush without an external tip")
            payload = PRESET_HEADER + zlib.compress(xml.encode("utf-8"), 9)
            changed = True

        output.extend(struct.pack(">I4s", len(payload), kind))
        output.extend(payload)
        output.extend(struct.pack(">I", zlib.crc32(kind + payload)))

    if not changed or kind != b"IEND":
        raise ValueError("Missing KPP preset metadata or PNG end marker")
    return bytes(output)


if __name__ == "__main__":
    source, destination = map(pathlib.Path, sys.argv[1:])
    destination.write_bytes(generate(source.read_bytes()))
