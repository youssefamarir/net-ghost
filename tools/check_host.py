#!/usr/bin/env python3
"""Run host-side format/decoder/JSON/installer tests without connected hardware."""
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent


def run(*args):
    subprocess.run(args, cwd=ROOT, check=True)


def main():
    compiler = os.environ.get('CC') or shutil.which('gcc')
    if not compiler:
        raise SystemExit('A host C compiler is required (set CC or install gcc).')
    with tempfile.TemporaryDirectory() as temporary:
        folder = Path(temporary)
        suffix = '.exe' if os.name == 'nt' else ''
        for name, sources in {
            'pcap': ['src/pcap_file.c', 'tests/test_pcap.c'],
            'poe': ['src/poe_decode.c', 'tests/test_poe.c'],
            'json': ['src/json.c', 'src/poe_decode.c', 'tests/json_fixture.c'],
        }.items():
            target = folder / (name + suffix)
            run(compiler, '-std=c11', '-Wall', '-Wextra', '-Werror', '-Wno-format-truncation',
                '-I', 'src', *sources, '-o', str(target))
            if name != 'json':
                run(str(target))
            else:
                for mode in ('', 'sensor-valid', 'sensor-warming', 'sensor-stale'):
                    data = json.loads(subprocess.check_output([str(target)] + ([mode] if mode else []), cwd=ROOT))
                    sensor = data['dev']['environment']
                    if mode == 'sensor-valid':
                        assert sensor['valid'] and sensor['gas_valid'] and sensor['temperature_c'] == 24.5
                    elif mode == 'sensor-warming':
                        assert sensor['valid'] and not sensor['gas_valid'] and sensor['gas_kohm'] is None
                    else:
                        assert not sensor['valid'] and sensor['temperature_c'] is None and sensor['gas_kohm'] is None
                    print('Sensor JSON ' + (mode or 'missing') + ' PASS', flush=True)
        node = shutil.which('node')
        if not node:
            raise SystemExit('Node.js is required for web JavaScript syntax checks.')
        for name in ('index.html', 'ble.html'):
            text = (ROOT / 'web' / name).read_text(encoding='utf-8')
            for index, script in enumerate(re.findall(r'<script>([\s\S]*?)</script>', text)):
                target = folder / (name + str(index) + '.js')
                target.write_text(script, encoding='utf-8')
                run(node, '--check', str(target))
            print('JavaScript syntax ' + name + ' PASS', flush=True)
    run(sys.executable, '-m', 'unittest', 'discover', '-s', 'tests', '-p', 'test_*.py')


if __name__ == '__main__':
    main()
