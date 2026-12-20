"""Resume an existing HCM099.BIN on a trusted, exclusive Standard 0.9.10 USB session.

The caller checks the board, firmware, SD and local package before invoking
resume. ask(command, timeout_seconds) returns response bytes stripped of the
NEXA_RESP: prefix, or raises TimeoutError for a missing acknowledgement. It
must reject resets/disconnects and drain late CITY replies before SLEEP.
SLEEP is an ordered read-only query, not a request to enter standby.
"""

import base64
import hashlib
import re
import zlib


def verified_size(payload, ask):
    stat = ask("SD_STAT /maps/HCM099.BIN", 12)
    m = re.fullmatch(rb"STAT ([0-9]{1,8})", stat)
    if not m or not 128 <= int(m[1]) <= len(payload):
        raise ValueError("No matching partial pack")
    size = int(m[1])
    expected = hashlib.sha256(memoryview(payload)[:size]).hexdigest().encode()
    if (
        ask("CITY_HASH", 180) != b"CITY " + expected
        or ask("SD_STAT /maps/HCM099.BIN", 12) != stat
    ):
        raise ValueError("Card content changed or prefix mismatch")
    return size


def resume(payload, ask, progress=None):
    if not payload.startswith(b"NXCITY01") or len(payload) > 36 * 1024 * 1024:
        raise ValueError("Unexpected pack")
    offset = verified_size(payload, ask)
    stalled = 0
    while offset < len(payload):
        block = payload[offset : offset + 2592]
        next_offset = offset + len(block)
        msg = f"CITY_NEXT {offset} {zlib.crc32(block):08x} {base64.b64encode(block).decode('ascii')}"
        try:
            reply = ask(msg, 3)
        except TimeoutError:
            if not re.fullmatch(
                rb"SLEEP ready=1 slices=\d+ ms=\d+ gpio=\d+ timer=\d+ err=0 fault=0",
                ask("SLEEP", 10),
            ):
                raise ValueError("Lost session boundary") from None
            recovered = verified_size(payload, ask)
            if not offset <= recovered <= next_offset:
                raise ValueError("Unexpected file position") from None
            stalled = stalled + 1 if recovered == offset else 0
            if stalled >= 3:
                raise ValueError("No progress") from None
            offset = recovered
        else:
            if reply != f"CITY AT {next_offset}".encode():
                raise ValueError("Device rejected block or position mismatch")
            offset = next_offset
            stalled = 0
        if progress:
            progress(offset)
    if verified_size(payload, ask) != len(payload):
        raise ValueError("Incomplete pack")
    return offset
