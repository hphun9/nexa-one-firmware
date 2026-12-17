"""Run the C UI protocol peer against the Linux daemon on two disposable PTYs."""
import json
import os
from pathlib import Path
import select
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
BACKEND = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else ROOT.parent / "nexa-one-radxa"


def read_line(stream):
    if not select.select([stream], [], [], 8)[0]:
        raise TimeoutError("Timed out waiting for a peer")
    line = stream.readline()
    if not line:
        raise EOFError("Peer exited")
    return line


def run():
    with tempfile.TemporaryDirectory() as work:
        port = Path(work) / "display"
        probe = Path(work) / "probe"
        subprocess.run(["cc", "-Icore/include", "tests/link_probe.c", "core/src/radxa_proto.c",
                        "core/src/iot_rules.c", "-lm", "-o", probe], cwd=ROOT, check=True)
        with subprocess.Popen([probe], stdin=subprocess.PIPE, stdout=subprocess.PIPE, bufsize=0) as peer, \
             subprocess.Popen([sys.executable, "-m", "radxa_daemon", "--serial", port], cwd=BACKEND,
                              stdin=subprocess.DEVNULL, stderr=subprocess.PIPE, bufsize=0) as daemon:
            try:
                for cycle in range(2):
                    master, slave = os.openpty()
                    try:
                        port.symlink_to(os.ttyname(slave))
                        while json.loads(read_line(daemon.stderr))["event"] != "usb_open":
                            pass
                        with os.fdopen(master, "rb", buffering=0, closefd=False) as stream:
                            for method in ("hello", "system.status"):
                                request = read_line(peer.stdout)
                                assert json.loads(request)["method"] == method
                                os.write(master, request)
                                reply = read_line(stream)
                                result = json.loads(reply)["result"]
                                if method == "system.status":
                                    print(f"Cycle {cycle + 1}", {k: result[k] for k in
                                          ("cpu", "ram", "temp", "disk", "network")})
                                peer.stdin.write(reply)
                    finally:
                        port.unlink(missing_ok=True)
                        os.close(slave)
                        os.close(master)
                if peer.wait(timeout=5):
                    raise RuntimeError("C protocol check failed")
                print("[PASS] Handshake, telemetry, timeout, PTY removal and reconnect")
            finally:
                daemon.terminate()
                if peer.poll() is None:
                    peer.terminate()


if __name__ == "__main__":
    run()
