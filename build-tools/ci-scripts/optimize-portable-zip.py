#!/usr/bin/env python3
# SPDX-License-Identifier: CC0-1.0
"""Remove bundled PyQt build tooling and retain all other payload bytes."""
import shutil
import sys
from copy import copy
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile

BUILD_ONLY = ("lib/site-packages/pyqtbuild/", "lib/site-packages/pyqt5/bindings/")
LICENSE_TERMS = ("license", "licence", "copying", "copyright", "notice", "authors", "legal")

def keep(relative):
    f = relative.casefold()
    return not f.startswith(BUILD_ONLY) or any(t in f for t in LICENSE_TERMS)

def rewrite(source, destination):
    source, destination = Path(source), Path(destination)
    if source.resolve() == destination.resolve():
        raise ValueError("Destination must differ from the original")
    with ZipFile(source) as src:
        files = src.infolist()
        executables = [f.filename for f in files if f.filename.casefold().endswith("/bin/krita.exe")]
        if len(executables) != 1:
            raise ValueError("Expected one packaged bin/krita.exe")
        prefix = executables[0][:-len("bin/krita.exe")]
        if any(not m.filename.startswith(prefix) for m in files if not m.is_dir()):
            raise ValueError("Archive contains files outside its application directory")
        retained = [m for m in files if keep(m.filename.removeprefix(prefix))]
        with ZipFile(destination, "w", compression=ZIP_DEFLATED, compresslevel=9) as out:
            out.comment = src.comment
            for member in retained:
                info = copy(member)
                # The empty physical directory is unnecessary, but retained for layout fidelity.
                out.writestr(info, src.read(member), ZIP_DEFLATED, compresslevel=9)
        if destination.stat().st_size > source.stat().st_size:
            # Fixed deflate level cannot always beat 7-Zip. Retain original compression
            # when the safe allowlist gives no net gain; never ship a bigger ZIP.
            shutil.copyfile(source, destination)
            retained = files
        with ZipFile(destination) as out:
            if out.testzip() is not None:
                raise ValueError("Optimized ZIP failed CRC verification")
            expected = {m.filename: (m.CRC, m.file_size) for m in retained}
            actual = {m.filename: (m.CRC, m.file_size) for m in out.infolist()}
            if expected != actual:
                raise ValueError("Retained member bytes differ")
        print(f"Portable ZIP: {source.stat().st_size} -> {destination.stat().st_size} bytes;"
              f" {len(files) - len(retained)} build-only entries removed")

if __name__ == "__main__":
    if len(sys.argv) != 3:
        raise SystemExit("usage: optimize-portable-zip.py INPUT.zip OUTPUT.zip")
    rewrite(*sys.argv[1:])
