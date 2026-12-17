#!/usr/bin/env python3
# SPDX-License-Identifier: CC0-1.0
import os
import re
import sys
from pathlib import Path, PurePosixPath
from zipfile import ZIP_DEFLATED, ZipFile

LAUNCHER_NAME = 'KritaEX.exe'
LEGACY_LAUNCHER_NAME = 'Krita EX.exe'
revision = os.environ.get('GITHUB_SHA', '')
source = 'https://github.com/lordbloxx/krita'
if re.fullmatch(r'[0-9a-f]{40}', revision):
    source += f'/tree/{revision}'

README = (
    'KritaEX para Windows x64\r\n\r\n'
    '1. Extraia o ZIP inteiro.\r\n'
    f'2. Clique duas vezes em {LAUNCHER_NAME} na pasta extraida.\r\n'
    '   O executavel tambem esta em bin\\krita.exe.\r\n'
    'Nao mova os arquivos para fora da pasta extraida.\r\n'
    '\r\n'
    'Versao experimental, derivada do Krita. Os creditos e licencas originais foram mantidos.\r\n'
    f'Codigo-fonte do fork: {source}\r\n'
)

if len(sys.argv) != 3:
    raise SystemExit('usage: add-krita-ex-launcher.py PORTABLE.zip LAUNCHER.exe')
launcher = Path(sys.argv[2])
if not launcher.is_file():
    raise SystemExit(f'Launcher not found: {launcher}')
with ZipFile(sys.argv[1], 'a', compression=ZIP_DEFLATED) as package:
    names = package.namelist()
    executables = [PurePosixPath(name) for name in names
                   if name.casefold().split('/')[-2:] == ['bin', 'krita.exe']]
    if len(executables) != 1:
        raise SystemExit('Expected exactly one bin/krita.exe in the portable ZIP')
    root = executables[0].parent.parent
    exe_member = (root / LAUNCHER_NAME).as_posix()
    readme_member = (root / 'LEIA-ME.txt').as_posix()
    folded = {name.casefold() for name in names}
    if any(member.casefold() in folded for member in (exe_member, (root / LEGACY_LAUNCHER_NAME).as_posix(), readme_member)):
        raise SystemExit('Archive already contains a KritaEX launcher or readme')
    package.write(launcher, exe_member)
    package.writestr(readme_member, README)
