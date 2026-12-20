import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
import build_city as city


class TestCity(unittest.TestCase):
    def test_direction(self):
        self.assertEqual(
            [
                city.direction({"oneway": s})
                for s in ("yes", "-1", "no", "alternating", "reversible")
            ],
            [1, -1, 0, 0, 0],
        )
        self.assertEqual(city.direction({"junction": "roundabout", "oneway": "no"}), 0)
        self.assertEqual(city.direction({"junction": "roundabout"}), 1)
        self.assertEqual(
            city.direction({"oneway": "yes", "oneway:conditional": "no @ (Mo-Fr)"}), 0
        )

    def test_segments(self):
        cells = {}
        city.add(cells, 3, -1, "Hẻm 1", [(2000, 100), (2070, 120), (2080, 150)])
        self.assertEqual(set(cells), {(0, 0), (1, 0)})
        self.assertEqual(cells[1, 0][0][2], [(2080, 150), (2070, 120), (2000, 100)])
        self.assertEqual(cells[0, 0][0][0], 131)
        self.assertEqual(len(city.label("Đ" * 60).encode()), 46)

    def test_device_protocol(self):
        code = (
            Path(__file__).resolve().parents[1] / "firmware/main/main.c"
        ).read_text()
        self.assertIn('"NEXA_CMD:CITY_BEGIN"', code)
        self.assertIn('"NEXA_CMD:CITY_HASH"', code)
        self.assertIn("O_WRONLY | O_CREAT | O_EXCL", code)
        self.assertIn("mbedtls_sha256_finish", code)

    def test_offset_checked_append(self):
        import base64
        import subprocess
        import tempfile
        import zlib

        code = (
            Path(__file__).resolve().parents[1] / "firmware/main/main.c"
        ).read_text()
        self.assertTrue(
            '"NEXA_CMD:CITY_NEXT "' in code, "missing resumable city receiver"
        )
        start = code.index("static int b64_char_val")
        end = code.index("\n}", code.index("static uint32_t city_next(")) + 2
        harness = (
            r"""
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <unistd.h>
#include <fcntl.h>
#include <string.h>
#define CITY_FILE "sample.bin"
"""
            + code[start:end]
            + r"""
int main(void) {
    char command[4096]; uint8_t buffer[2800];
    while (fgets(command,sizeof(command),stdin)) {
        command[strcspn(command,"\n")]=0;
        printf("%u\n",(unsigned)city_next(command,buffer));
    }
    return 0;
}
"""
        )

        def frame(offset, data):
            return f"{offset} {zlib.crc32(data):08x} {base64.b64encode(data).decode()}"

        payload = city.pack(
            {(30, 40): [(3, "Hẻm", [(61441, 81921), (61442, 81922)])]},
            [(0, "Chợ", 61441, 81921)],
        )
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "receiver.c").write_text(harness)
            subprocess.run(
                [
                    "cc",
                    "-std=gnu11",
                    "-Wall",
                    "-Werror",
                    "receiver.c",
                    "-o",
                    "receiver",
                ],
                cwd=root,
                check=True,
            )

            def send(*lines):
                reply = subprocess.run(
                    [str(root / "receiver")],
                    input="\n".join(lines) + "\n",
                    capture_output=True,
                    cwd=root,
                    text=True,
                    check=True,
                )
                return [int(x) for x in reply.stdout.splitlines()]

            path = root / "sample.bin"
            msg = frame(128, payload[128:145])
            self.assertEqual(send(msg), [0])
            self.assertFalse(path.exists())
            path.write_bytes(b"x" * 128)
            self.assertEqual(send(msg), [0])
            self.assertEqual(path.read_bytes(), b"x" * 128)
            path.write_bytes(payload[:128])
            self.assertEqual(
                send(
                    "128 00000000 YWJj",
                    "-1 352441c2 YWJj",
                    frame(129, b"abc"),
                    frame(128, b"x" * 512),
                    "128",
                    msg,
                    msg,
                ),
                [0, 0, 0, 0, 0, 145, 0],
            )
            self.assertEqual(path.read_bytes(), payload[:145])
            self.assertEqual(
                send(frame(145, payload[145:]), frame(len(payload), b"x")),
                [len(payload), 0],
            )
            self.assertEqual(path.read_bytes(), payload)

    def test_resume_after_ack_loss(self):
        import base64
        import hashlib
        import zlib

        import city_transfer as usb

        payload = b"NXCITY01" + bytes(range(256)) * 80
        for reason in (
            "before",
            "after",
            "damaged",
            "other",
            "partial",
            "rejected",
            "overrun",
        ):
            disk = bytearray(payload[:128])
            lost = False
            writes = 0
            if reason == "other":
                disk[-1] ^= 1
            if reason == "overrun":
                disk.extend(payload)

            def ask(msg, seconds, disk=disk, reason=reason):
                nonlocal lost, writes
                if msg == "SD_STAT /maps/HCM099.BIN":
                    return b"STAT " + str(len(disk)).encode()
                if msg == "CITY_HASH":
                    return b"CITY " + hashlib.sha256(disk).hexdigest().encode()
                if msg == "SLEEP":
                    return b"SLEEP ready=1 slices=0 ms=0 gpio=0 timer=0 err=0 fault=0"
                command, offset, crc, b64 = msg.split()
                self.assertEqual(command, "CITY_NEXT")
                self.assertEqual(int(offset), len(disk))
                block = base64.b64decode(b64, validate=True)
                self.assertLessEqual(len(block), 2700)
                self.assertEqual(int(crc, 16), zlib.crc32(block))
                writes += 1
                if reason == "rejected":
                    return b"CITY AT 0"
                if not lost:
                    lost = True
                    if reason == "before":
                        raise TimeoutError()
                    if reason == "partial":
                        disk.extend(block[:100])
                        raise TimeoutError()
                    disk.extend(block)
                    if reason == "damaged":
                        disk[-1] ^= 1
                    raise TimeoutError()
                disk.extend(block)
                return b"CITY AT " + str(len(disk)).encode()

            if reason in ("before", "after", "partial"):
                usb.resume(payload, ask)
                self.assertEqual(payload, disk)
            else:
                with self.assertRaises(ValueError):
                    usb.resume(payload, ask)
                self.assertLessEqual(writes, 1)
                if reason in ("other", "overrun"):
                    self.assertEqual(writes, 0)
