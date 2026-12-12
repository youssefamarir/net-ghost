#!/usr/bin/env python3
"""Back up, flash and verify one explicitly identified 16 MB ESP32-S3."""
import argparse
import hashlib
import json
import re
import subprocess
import sys
from pathlib import Path
from serial.tools import list_ports

ROOT = Path(__file__).resolve().parent.parent


def assert_target(port, serial_number):
    device = next((p for p in list_ports.comports() if p.device == port), None)
    if device is None or device.serial_number != serial_number:
        raise SystemExit('Stopped: the selected port does not match the expected USB serial.')
    return device


def load_images(folder):
    folder = Path(folder)
    partition = 'partitions.bin' if (folder / 'partitions.bin').is_file() else 'partition-table.bin'
    images = [(0, folder / 'bootloader.bin'), (0x8000, folder / partition),
              (0x10000, folder / 'firmware.bin')]
    for _, path in images:
        if not path.is_file():
            raise SystemExit('Missing firmware image: ' + str(path))
    app = images[-1][1].read_bytes()
    if len(app) < 256 or app[0] != 0xe9 or app[32:36] != bytes.fromhex('3254cdab'):
        raise SystemExit('Invalid ESP-IDF application image.')
    version = app[48:80].split(b'\0', 1)[0].decode('ascii', 'replace')
    if not re.fullmatch(r'[A-Za-z0-9._+\-]{1,31}', version):
        raise SystemExit('Invalid application version.')
    manifest = folder / 'manifest.json'
    if manifest.is_file():
        metadata = json.loads(manifest.read_text(encoding='utf-8'))
        if metadata.get('version') != version or metadata.get('chip') != 'esp32s3':
            raise SystemExit('Image version or target differs from its manifest.')
        for _, path in images:
            if hashlib.sha256(path.read_bytes()).hexdigest() != metadata.get('sha256', {}).get(path.name):
                raise SystemExit('Image checksum mismatch: ' + path.name)
    header = ROOT / 'src/buster.h'
    if header.is_file():
        match = re.search(r'#define\s+FW_VERSION\s+"([^"]+)"', header.read_text(encoding='utf-8'))
        if not match or match.group(1) != version:
            raise SystemExit('Source and image versions differ. Reconfigure and rebuild first.')
    return version, images


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--port', required=True, help='Explicit port, e.g. COM9 or /dev/ttyACM0')
    parser.add_argument('--serial', required=True, help='Expected USB serial from serial.tools.list_ports -v')
    parser.add_argument('--images', type=Path, default=ROOT / 'firmware')
    parser.add_argument('--backup', type=Path, help='Existing original 16 MB backup, or destination for a new one')
    parser.add_argument('--erase', action='store_true', help='Erase all settings and captures after a complete backup')
    parser.add_argument('--baud', type=int, default=921600)
    args = parser.parse_args()
    version, images = load_images(args.images)
    safe_id = re.sub(r'[^A-Za-z0-9_-]', '', args.serial)[:64]
    backup = args.backup or ROOT / 'backups' / ('esp32s3-' + safe_id + '-before-update.bin')

    def tool(*parameters):
        assert_target(args.port, args.serial)
        subprocess.run([sys.executable, '-m', 'esptool', '--chip', 'esp32s3',
                        '--port', args.port, '--baud', str(args.baud), *parameters], check=True)

    assert_target(args.port, args.serial)
    if not backup.exists():
        backup.parent.mkdir(parents=True, exist_ok=True)
        partial = backup.with_suffix(backup.suffix + '.partial')
        tool('read-flash', '0x0', '0x1000000', str(partial))
        if partial.stat().st_size != 0x1000000:
            raise SystemExit('Stopped: the recovery backup is incomplete.')
        partial.replace(backup)
    if backup.stat().st_size != 0x1000000:
        raise SystemExit('Stopped: a complete 16 MB backup is required.')
    backup_digest = hashlib.sha256(backup.read_bytes()).hexdigest()
    if args.erase:
        tool('erase-flash')
    pairs = [value for address, path in images for value in (hex(address), str(path))]
    options = ['--flash-mode', 'dio', '--flash-size', '16MB', '--flash-freq', '80m']
    tool('write-flash', *options, *pairs)
    tool('verify-flash', *options, *pairs)
    record = {'version': version, 'port': args.port, 'usb_serial': args.serial,
              'backup_sha256': backup_digest, 'verified': True,
              'images': {p.name: hashlib.sha256(p.read_bytes()).hexdigest() for _, p in images}}
    (ROOT / 'flash-verification.json').write_text(json.dumps(record, indent=2) + '\n', encoding='utf-8')
    print('Net Ghost ' + version + ' flashed and verified on ' + args.port)


if __name__ == '__main__':
    main()
