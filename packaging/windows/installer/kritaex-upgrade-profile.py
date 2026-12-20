#!/usr/bin/env python3
# SPDX-License-Identifier: CC0-1.0
"""Seed or verify the production profile of a disposable Windows CI runner."""

import argparse
import configparser
import os
import sqlite3
import struct
from pathlib import Path
import zlib


BRUSH = 'EX Upgrade Sentinel'
BRUSH_FILE = 'EX_Upgrade_Sentinel.kpp'
TAG = 'EX Upgrade Profile Test'
ACCENT = '#387ac2'
THEME = f'KritaEX {ACCENT}'
PNG_SIGNATURE = b'\x89PNG\r\n\x1a\n'


def clone_preset(data):
    if not data.startswith(PNG_SIGNATURE):
        raise ValueError('The v0.4 seed is not a KPP PNG')
    out = bytearray(PNG_SIGNATURE)
    position = len(PNG_SIGNATURE)
    changed = False
    while position < len(data):
        length, kind = struct.unpack_from('>I4s', data, position)
        chunk = data[position + 8:position + 8 + length]
        if kind == b'zTXt' and chunk.startswith(b'preset\0\0'):
            xml = zlib.decompress(chunk[8:])
            original = b'<Preset name="Krita EX Ink"'
            if changed or xml.count(original) != 1:
                raise ValueError('Unexpected preset identity in the v0.4 seed')
            xml = xml.replace(original, b'<Preset name="' + BRUSH.encode('ascii') + b'"', 1)
            chunk = b'preset\0\0' + zlib.compress(xml)
            changed = True
        out += struct.pack('>I', len(chunk)) + kind + chunk + struct.pack('>I', zlib.crc32(kind + chunk))
        position += length + 12
    if not changed:
        raise ValueError('No compressed brush preset found in the v0.4 seed')
    return bytes(out)


def write_new(path, content):
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open('xb') as target:
        target.write(content)


def seed(profile, config, source):
    if profile.exists() or config.exists():
        raise RuntimeError('Refusing to seed a pre-existing Krita profile or settings file')
    preset = profile / 'paintoppresets' / BRUSH_FILE
    write_new(preset, clone_preset(source.read_bytes()))
    write_new(preset.with_suffix('.tag'), (
        f'[Desktop Entry]\nType=Tag\nResourceType=paintoppreset\nName={TAG}\n'
        f'URL={TAG}\nDefault Resources={BRUSH_FILE}\n'
    ).encode('utf-8'))
    write_new(profile / 'color-schemes' / f'KritaEX-{ACCENT[1:]}.colors', (
        f'[General]\nName={THEME}\nColorScheme={THEME}\n\n[KritaEX]\nAccent={ACCENT}\n'
    ).encode('utf-8'))
    write_new(config, f'[theme]\nTheme={THEME}\n'.encode('utf-8'))


def verify(profile, config, source):
    if (profile / 'paintoppresets' / BRUSH_FILE).read_bytes() != clone_preset(source.read_bytes()):
        raise RuntimeError('Custom brush bytes changed')
    parsed = configparser.RawConfigParser(strict=False)
    # KConfig serializes ungrouped entries before the first [section].
    # Treat them as a separate group while checking the actual [theme].
    parsed.read_string('[KritaEX test ungrouped entries]\n' + config.read_text(encoding='utf-8-sig'))
    if parsed.get('theme', 'Theme', fallback='') != THEME:
        raise RuntimeError('The custom theme was not retained')
    database = (profile / 'resourcecache.sqlite').resolve().as_uri()
    with sqlite3.connect(database + '?mode=ro', uri=True) as db:
        row = db.execute('''
            SELECT 1 FROM resources r
            JOIN resource_tags rt ON rt.resource_id = r.id
            JOIN tags t ON t.id = rt.tag_id
            WHERE r.filename = ? AND r.status = 1 AND t.url = ?
              AND t.active = 1 AND rt.active = 1
        ''', (BRUSH_FILE, TAG)).fetchone()
    if row is None:
        raise RuntimeError('The custom brush and its tag were not both indexed and linked')
    print('Upgrade profile retained the selected theme and indexed the custom brush with its tag')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action', choices=('seed', 'verify'))
    parser.add_argument('profile', type=Path)
    parser.add_argument('config', type=Path)
    parser.add_argument('source', type=Path)
    args = parser.parse_args()
    if os.environ.get('GITHUB_ACTIONS') != 'true' and args.action == 'seed':
        parser.error('profile seeding is only permitted on an isolated GitHub Actions runner')
    (seed if args.action == 'seed' else verify)(args.profile, args.config, args.source)


if __name__ == '__main__':
    main()
