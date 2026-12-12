import hashlib
import importlib.util
import json
from pathlib import Path
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch

path = Path(__file__).resolve().parent.parent / 'tools/flash_verified.py'
spec = importlib.util.spec_from_file_location('flash_verified', path)
flash = importlib.util.module_from_spec(spec)
spec.loader.exec_module(flash)


class FlashSafetyTests(unittest.TestCase):
    def test_wrong_device_is_rejected(self):
        ports = [SimpleNamespace(device='COM9', serial_number='ANOTHER-BOARD')]
        with patch.object(flash.list_ports, 'comports', return_value=ports):
            with self.assertRaises(SystemExit):
                flash.assert_target('COM9', 'EXPECTED-BOARD')

    def test_explicit_matching_device_is_accepted(self):
        port = SimpleNamespace(device='COM9', serial_number='EXPECTED-BOARD')
        with patch.object(flash.list_ports, 'comports', return_value=[port]):
            self.assertIs(flash.assert_target('COM9', 'EXPECTED-BOARD'), port)

    def test_manifest_rejects_corruption(self):
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory)
            app = bytearray(256)
            app[0] = 0xe9
            app[32:36] = bytes.fromhex('3254cdab')
            app[48:53] = b'2.2.1'
            for name, content in [('bootloader.bin', b'boot'), ('partition-table.bin', b'partition'), ('firmware.bin', app)]:
                (folder / name).write_bytes(content)
            digests = {p.name: hashlib.sha256(p.read_bytes()).hexdigest() for p in folder.iterdir()}
            (folder / 'manifest.json').write_text(json.dumps({'version': '2.2.1', 'chip': 'esp32s3', 'sha256': digests}))
            self.assertEqual(flash.load_images(folder)[0], '2.2.1')
            (folder / 'bootloader.bin').write_bytes(b'changed')
            with self.assertRaises(SystemExit):
                flash.load_images(folder)

    def test_bad_application_descriptor_is_rejected(self):
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory)
            for name in ('bootloader.bin', 'partition-table.bin', 'firmware.bin'):
                (folder / name).write_bytes(bytes(256))
            with self.assertRaises(SystemExit):
                flash.load_images(folder)


if __name__ == '__main__':
    unittest.main()
