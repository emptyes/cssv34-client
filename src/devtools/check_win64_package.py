#!/usr/bin/env python3
"""Check the packed Windows client before uploading it. No extraction or DLL loading."""

import argparse
from pathlib import Path
import re
import struct
import zipfile


# Optional interfaces live in several DLLs. A missing match silently disables
# part of the profiler, so check both sides against the headers of this build.
INTERFACES = {
    'bin/engine.dll': ('RENDER', 'MATERIAL'),
    'cstrike/bin/client.dll': ('RENDER', 'PHYSICS'),
    'bin/vphysics.dll': ('PHYSICS',),
    'bin/vguimatsurface.dll': ('RENDER', 'TEXTURE'),
    'bin/materialsystem.dll': ('MATERIAL', 'TEXTURE', 'PRESENT'),
    'bin/shaderapidx9.dll': ('PRESENT',),
}
REQUIRED = set(INTERFACES) | {
    'hl2_launcher.exe', 'css_launcher.exe', 'bin/launcher.dll', 'bin/tier0.dll',
    'bin/vstdlib.dll', 'bin/filesystem_stdio.dll', 'bin/datacache.dll',
    'bin/inputsystem.dll', 'bin/vgui2.dll', 'bin/studiorender.dll',
    'bin/stdshader_dx9.dll', 'bin/gameui.dll', 'bin/serverbrowser.dll',
    'bin/steam_api.dll', 'bin/sdl2.dll', 'bin/dxvk/d3d9.dll', 'bin/dxvk/license.txt',
}


def interface_versions():
    public = Path(__file__).resolve().parents[1] / 'public'
    versions = {}
    for header in ('timedemo_render.h', 'timedemo_material.h', 'timedemo_physics.h'):
        for name, value in re.findall(rb'#define\s+TIMEDEMO_(\w+)_VERSION\s+"([^"]+)"',
                                      (public / header).read_bytes()):
            versions[name.decode('ascii')] = value
    return versions


def check_package(archive, revision):
    versions = interface_versions()
    seen = set()
    binaries = 0
    for entry in archive.infolist():
        if entry.is_dir():
            continue
        name = entry.filename.lower()
        if name in seen:
            raise ValueError(f'duplicate Windows path: {entry.filename}')
        seen.add(name)
        if name.endswith('.pdb'):
            raise ValueError(f'debug symbols belong in the separate archive: {name}')

        data = archive.read(entry)  # also verifies the ZIP entry CRC
        if not name.endswith(('.dll', '.exe')):
            continue
        # The PE signature is followed by the COFF machine and, after
        # the 20-byte COFF header, the optional header magic (PE32+).
        if len(data) < 64 or data[:2] != b'MZ':
            raise ValueError(f'{name}: missing DOS header')
        pe = struct.unpack_from('<I', data, 60)[0]
        if (data[pe:pe+6] != b'PE\0\0\x64\x86' or data[pe+24:pe+26] != b'\x0b\x02'):
            raise ValueError(f'{name}: expected an AMD64 PE32+ binary')
        binaries += 1
        if name == 'bin/engine.dll' and revision.encode('ascii') not in data:
            raise ValueError(f'{name}: expected build {revision}')
        for key in INTERFACES.get(name, ()):
            if key not in versions:
                raise ValueError(f'missing TIMEDEMO_{key}_VERSION in public headers')
            if versions[key] + b'\0' not in data:
                raise ValueError(f'{name}: missing {versions[key].decode("ascii")}')

    missing = REQUIRED - seen
    if missing:
        raise ValueError('missing files: ' + ', '.join(sorted(missing)))
    print(f'Windows package OK: {len(seen)} files, {binaries} AMD64 binaries, '
          f'{len(versions)} timedemo interfaces, engine revision {revision}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('archive', type=Path)
    parser.add_argument('revision', help='full Git commit ID used to build the engine')
    args = parser.parse_args()
    if not re.fullmatch(r'[0-9a-f]{40}(?:[0-9a-f]{24})?', args.revision):
        parser.error('expected a full Git commit ID')
    try:
        with zipfile.ZipFile(args.archive) as archive:
            check_package(archive, args.revision)
    except (OSError, ValueError, zipfile.BadZipFile) as exc:
        parser.exit(1, f'{args.archive}: {exc}\n')
