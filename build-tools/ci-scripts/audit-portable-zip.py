#!/usr/bin/env python3
# SPDX-License-Identifier: CC0-1.0
"""Measure a portable ZIP without extracting or mutating its payload."""

import argparse
import hashlib
import json
from collections import defaultdict
from pathlib import Path, PurePosixPath
from zipfile import ZipFile


def audit(path):
    with ZipFile(path) as archive:
        files = [member for member in archive.infolist() if not member.is_dir()]
        paths = [PurePosixPath(member.filename) for member in files]
        roots = {member.parts[0] for member in paths}
        if len(roots) != 1 or any(
            len(member.parts) < 2 or member.is_absolute() or '..' in member.parts
            or '\\' in str(member) or ':' in str(member)
            for member in paths
        ):
            raise ValueError('Expected only files beneath a single application root')
        relative_paths = [str(member.relative_to(member.parts[0])) for member in paths]
        if len({member.casefold() for member in relative_paths}) != len(files):
            raise ValueError('Archive contains overlapping Windows paths')
        folders = defaultdict(lambda: {'files': 0, 'compressed_bytes': 0, 'extracted_bytes': 0})
        hashes = defaultdict(list)
        members = []
        candidates = defaultdict(list)
        for local, member in zip(relative_paths, files):
            parent = local.split('/', 1)[0] if '/' in local else '(root)'
            folder = folders[parent]
            folder['files'] += 1
            folder['compressed_bytes'] += member.compress_size
            folder['extracted_bytes'] += member.file_size
            members.append({'path': local, 'compressed_bytes': member.compress_size,
                            'extracted_bytes': member.file_size})
            # Prefilter on CRC/length. Only hashes confirm duplicates, and placement
            # can still be required for separate runtime loaders.
            if member.file_size:
                candidates[member.file_size, member.CRC].append((local, member))
        for candidates_of_size in candidates.values():
            if len(candidates_of_size) > 1:
                for local, member in candidates_of_size:
                    with archive.open(member) as stream:
                        digest = hashlib.file_digest(stream, 'sha256').hexdigest()
                    hashes[digest].append(local)
        return {
            'zip_bytes': path.stat().st_size,
            'extracted_bytes': sum(member.file_size for member in files),
            'file_count': len(files),
            'folders': dict(sorted(folders.items())),
            'largest_members_by_compressed_size': sorted(
                members, key=lambda member: (-member['compressed_bytes'], member['path'])
            )[:30],
            'identical_members_by_sha256': {
                digest: sorted(group) for digest, group in sorted(hashes.items()) if len(group) > 1
            },
        }


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('archive', type=Path)
    parser.add_argument('output', type=Path)
    arguments = parser.parse_args()
    if arguments.archive.resolve() == arguments.output.resolve():
        parser.error('Output must differ from the source ZIP')
    report = audit(arguments.archive)
    arguments.output.write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
    print(f"Portable ZIP: {report['zip_bytes']} bytes; "
          f"extracted payload: {report['extracted_bytes']} bytes across {report['file_count']} files")
