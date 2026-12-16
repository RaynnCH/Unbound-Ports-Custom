"""Create a BPS conversion recipe from decompressed cartridge files and a validated quest O2R."""
import argparse
import re
import struct
import subprocess
import tempfile
import zipfile
import zlib
from pathlib import Path


def number(value):
    result = bytearray()
    while value >= 128:
        result.append(value & 127)
        value = (value >> 7) - 1
    result.append(value | 128)
    return result


def encode(source, archive, output):
    donor = source.read_bytes()
    with tempfile.TemporaryDirectory(dir=output.parent) as tmp:
        target = Path(tmp) / 'world.o2r'
        with zipfile.ZipFile(archive) as world, zipfile.ZipFile(target, 'w') as normalized:
            for name in sorted(world.namelist()):
                entry = zipfile.ZipInfo(name)
                if name.endswith('title_wordmark'):
                    entry.compress_type = zipfile.ZIP_DEFLATED
                normalized.writestr(entry, world.read(name))
        data = target.read_bytes()
        delta = Path(tmp) / 'delta'
        subprocess.run(['xdelta3', '-B', '134217728', '-W', '16777216', '-S', 'none', '-A',
                        '-e', '-s', source, target, delta], check=True)
        dump = subprocess.check_output(['xdelta3', 'printdelta', delta], text=True)
    if dump.count('VCDIFF window number:') != 1:
        raise ValueError('Expected a single conversion window')
    recipe = bytearray(b'BPS1') + number(len(donor)) + number(len(data)) + number(0)
    pos = 0
    previous = {'S': 0, 'T': 0}
    for line in dump.splitlines():
        if not re.match(r'^\s*\d+\s+\d+\s+', line):
            continue
        if int(line.split()[0]) != pos:
            raise ValueError('Noncontiguous conversion')
        for op, length, kind, offset in re.findall(r'(ADD|RUN|CPY_\d+)\s+(\d+)(?:\s+([ST])@(\d+))?', line):
            length = int(length)
            if kind:
                start = int(offset)
                origin = donor if kind == 'S' else data
                if origin[start:start + length] != data[pos:pos + length]:
                    raise ValueError(f'Copy mismatch at {pos}')
                recipe += number(((length - 1) << 2) | (2 if kind == 'S' else 3))
                distance = start - previous[kind]
                recipe += number((abs(distance) << 1) | (distance < 0))
                previous[kind] = start + length
            else:
                recipe += number(((length - 1) << 2) | 1) + data[pos:pos + length]
            pos += length
    if pos != len(data):
        raise ValueError('Incomplete conversion')
    recipe += struct.pack('<II', zlib.crc32(donor), zlib.crc32(data))
    recipe += struct.pack('<I', zlib.crc32(recipe))
    with zipfile.ZipFile(output, 'w') as bundle:
        entry = zipfile.ZipInfo('conversion.bps')
        entry.compress_type = zipfile.ZIP_DEFLATED
        bundle.writestr(entry, recipe)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('donor', 'archive', 'output'):
        parser.add_argument(name, type=Path)
    args = parser.parse_args()
    encode(args.donor, args.archive, args.output)
