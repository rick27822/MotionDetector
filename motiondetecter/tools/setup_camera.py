#!/usr/bin/env python3
"""Install camera worker dependencies in this checkout's private environment."""
import argparse
from pathlib import Path
import subprocess
import sys


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--python", default=sys.executable, help="Python 3.11+ executable")
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[2]
    module = root / "modules/camera"
    env = module / ".venv"
    python = env / ("Scripts/python.exe" if sys.platform == "win32" else "bin/python")
    if not python.is_file():
        subprocess.run([args.python, "-m", "venv", str(env)], check=True)
    requirements = module / ("requirements-macos.txt" if sys.platform == "darwin" else "requirements.txt")
    subprocess.run([str(python), "-m", "pip", "install", "-r", str(requirements)], check=True)
    subprocess.run([str(python), "-c", "import cv2, av, aiohttp, aiortc, qrcode, cryptography"], check=True)
    print("Camera runtime ready:", python)


if __name__ == "__main__":
    main()
