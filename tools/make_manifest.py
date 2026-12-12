#!/usr/bin/env python3
"""Write version metadata and SHA-256 sums for a directory of built release images."""
import argparse
import hashlib
import json
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder', nargs='?', type=Path, default=Path('firmware'))
    args = parser.parse_args()
    files = ['bootloader.bin', 'partition-table.bin', 'firmware.bin']
    app = (args.folder / 'firmware.bin').read_bytes()
    if app[:1] != b'\xe9' or app[32:36] != bytes.fromhex('3254cdab'):
        raise SystemExit('Invalid ESP-IDF application image.')
    version = app[48:80].split(b'\0', 1)[0].decode('ascii')
    digests = {name: hashlib.sha256((args.folder / name).read_bytes()).hexdigest() for name in files}
    metadata = {'version': version, 'chip': 'esp32s3', 'flash_mode': 'dio', 'flash_size': '16MB', 'flash_freq': '80m',
                'offsets': {'bootloader.bin': '0x0', 'partition-table.bin': '0x8000', 'firmware.bin': '0x10000'}, 'sha256': digests}
    (args.folder / 'manifest.json').write_text(json.dumps(metadata, indent=2) + '\n', encoding='utf-8')
    (args.folder / 'SHA256SUMS').write_text(''.join(digest + '  ' + name + '\n' for name, digest in digests.items()), encoding='utf-8')
    print('Manifest generated for Net Ghost ' + version)


if __name__ == '__main__':
    main()
