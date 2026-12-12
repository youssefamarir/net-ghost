#!/usr/bin/env python3
"""Collect logs or trigger local checks on one USB-serial-matched Net Ghost."""
import argparse
from pathlib import Path
import re
import time
import serial
from flash_verified import assert_target


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--port', required=True)
    parser.add_argument('--serial', required=True)
    parser.add_argument('--seconds', type=int, default=25)
    parser.add_argument('--command', choices=('check', 'cybercheck', 'files', 'ble'))
    parser.add_argument('--output', type=Path, default=Path('device-validation.log'))
    args = parser.parse_args()
    assert_target(args.port, args.serial)
    connection = serial.Serial()
    connection.port = args.port
    connection.baudrate = 115200
    connection.timeout = 0.2
    connection.dtr = connection.rts = False
    connection.open()
    received = bytearray()
    try:
        if args.command:
            connection.write((args.command + '\n').encode('ascii'))
        start = time.monotonic()
        while time.monotonic() - start < args.seconds:
            received.extend(connection.read(connection.in_waiting or 1))
    finally:
        connection.close()
    text = received.decode('utf-8', 'replace')
    args.output.write_text(text, encoding='utf-8')
    lines = [line for line in text.splitlines() if any(word in line.lower() for word in
             ('bme688', 'heap', 'selfcheck', 'ble_scan', 'panic', 'abort', 'guru', 'brownout'))]
    print('\n'.join(lines[-75:]) or 'No application logs received.')
    if re.search(r'Guru Meditation|abort\(\) was called|Brownout detector|selfcheck:.*(?:\bFAIL\b|failed:)', text):
        raise SystemExit('A device check failed. See ' + str(args.output))
    if args.command in ('ble', 'cybercheck') and not re.search(r'ble_scan: \d+ devices / \d+ advertisements', text):
        raise SystemExit('BLE completion was not observed. Check errors or collect a longer log.')


if __name__ == '__main__':
    main()
