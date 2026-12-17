"""Exercise the update path with synthetic flash contents and no serial I/O."""

import hashlib
import json
from pathlib import Path
import struct
import tempfile
import unittest

from scripts import update_app as fw


class UpdateTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.info = "Chip ID: 9\nSecure Boot: Disabled\nFlash Encryption: Disabled"
        self.capacity = "Detected flash size: 16MB"
        self.calls = []
        self.corrupt_copy = False
        self.table = bytearray(0xC00)
        struct.pack_into("<HBBII", self.table, 64, 0x50AA, 0, 0, fw.APP, fw.APP_SIZE)
        app = bytearray(288)
        app[0], app[12], app[23] = 0xE9, 9, 1
        struct.pack_into("<I", app, 32, 0xABCD5432)
        app[80:80 + len(fw.PROJECT)] = fw.PROJECT.encode()
        self.image = bytes(app) + hashlib.sha256(app).digest()
        self.flash = bytearray(fw.FLASH_SIZE)
        self.flash[fw.TABLE:fw.TABLE + len(self.table)] = self.table
        self.flash[fw.APP:fw.APP + len(app)] = app

    def tool(self, command, *args, probe=False, reset=False):
        self.calls.append(command)
        self.assertEqual(reset, command == "verify_flash")
        if command == "get_security_info":
            return self.info
        if command == "flash_id":
            return self.capacity
        if command == "read_flash":
            self.assertEqual(args[:2], ("0x0", "0x1000000"))
            if self.corrupt_copy and self.calls.count(command) == 2:
                self.flash[-1] ^= 1
            Path(args[2]).write_bytes(self.flash)
        else:
            self.assertIn(command, ("write_flash", "verify_flash"))
            self.assertEqual(args[0], "0x10000")
            self.assertEqual(Path(args[1]).read_bytes(), self.image)

    def update(self):
        fw.update(self.tool, self.root, self.table, self.image)

    def test_update(self):
        self.update()
        self.assertEqual(self.calls, ["get_security_info", "flash_id", "read_flash",
                                      "read_flash", "write_flash", "verify_flash"])
        digest = hashlib.sha256(self.flash).hexdigest()
        self.assertEqual((self.root / "SHA256SUMS").read_text(),
                         f"{digest}  current.bin\n{digest}  check.bin\n")

    def test_skip_identical_image(self):
        self.flash[fw.APP:fw.APP + len(self.image)] = self.image
        self.update()
        self.assertNotIn("write_flash", self.calls)
        self.assertEqual(self.calls[-1], "verify_flash")

    def test_reject_inconsistent_backup(self):
        self.corrupt_copy = True
        with self.assertRaisesRegex(ValueError, "copies differ"):
            self.update()
        self.assertNotIn("write_flash", self.calls)

    def test_reject_unknown_firmware_or_layout(self):
        for offset in (fw.TABLE, fw.APP + 80):
            with self.subTest(offset=offset):
                self.flash[offset] ^= 1
                with self.assertRaises(ValueError):
                    self.update()
                self.flash[offset] ^= 1
                self.assertNotIn("write_flash", self.calls)

    def test_reject_unknown_or_protected_hardware(self):
        for field, value in (("info", ""), ("info", self.info.replace("Disabled", "Enabled")),
                             ("capacity", "Detected flash size: 8MB")):
            with self.subTest(field=field, value=value):
                old = getattr(self, field)
                setattr(self, field, value)
                with self.assertRaises(ValueError):
                    self.update()
                setattr(self, field, old)
                self.assertNotIn("read_flash", self.calls)
                self.assertNotIn("write_flash", self.calls)

    def test_check_generated_images(self):
        files = {"0x10000": fw.PROJECT + ".bin", "0x8000": "partition_table/partition-table.bin"}
        (self.root / "flasher_args.json").write_text(json.dumps({"flash_files": files}))
        (self.root / "partition_table").mkdir()
        (self.root / files["0x8000"]).write_bytes(self.table)
        app = self.root / files["0x10000"]
        app.write_bytes(self.image)
        self.assertEqual(fw.build_images(self.root), (self.table, self.image))
        app.write_bytes(self.image[:-1])
        with self.assertRaisesRegex(ValueError, "digest"):
            fw.build_images(self.root)
