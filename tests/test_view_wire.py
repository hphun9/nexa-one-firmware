"""Cross-repository USB frame test; pass the display driver checkout explicitly."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile


def main():
    sys.path.insert(0, str(Path(sys.argv[1]).resolve()))
    from nexa_mirror import packet
    root = Path(__file__).resolve().parents[1]
    pixels = bytes.fromhex('00f8e0071f00ffff') + os.urandom(307200 - 8)
    frame = b''.join(packet(3, 7, pixels))
    bad = bytearray(frame)
    bad[420] = 65 if bad[420] != 65 else 66
    cases = bad + frame.replace(b'MXE 7', b'MXE 8') + frame.replace(b'MXB 3', b'MXB 4') + frame
    with tempfile.TemporaryDirectory() as d:
        exe = str(Path(d) / 'wire')
        subprocess.run(['cc', '-Wall', '-Werror', '-O1', '-Ifirmware/main',
                        'tests/mirror_rx_test.c', 'firmware/main/mirror_rx.c', '-lz', '-o', exe],
                       cwd=root, check=True)
        subprocess.run([exe], input=cases, check=True)


if __name__ == '__main__':
    main()
