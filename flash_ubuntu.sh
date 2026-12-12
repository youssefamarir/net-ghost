#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")"
if [[ $# -ne 2 ]]; then
    echo 'Usage: bash flash_ubuntu.sh YOUR_PORT YOUR_USB_SERIAL'
    exit 1
fi
python3 -m venv .venv-flash
PYTHON="$PWD/.venv-flash/bin/python"
"$PYTHON" -m pip install -r tools/requirements.txt
"$PYTHON" tools/flash_verified.py --port "$1" --serial "$2"
