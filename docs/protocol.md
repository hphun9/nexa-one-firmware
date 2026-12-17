# NEXA v1 monitor protocol

The ESP32-S3 initiates requests. The Linux service replies and can publish events. This page documents the Phase 1 subset shared by `core/src/radxa_proto.c` and `radxa_daemon/protocol.py`. Map operations stay local and generate no messages.

## Framing and envelope

The serial transport uses one UTF-8 JSON object per LF-terminated line. Send compact JSON. Escape embedded newlines. The host sets raw 115200 line coding for USB CDC. Always keep the JSON payload at or below 4095 bytes to fit both endpoints. The firmware reserves the last byte of its 4096-byte buffer for termination and skips oversized lines. The daemon accepts up to 4096 bytes and discards longer frames until LF. The serial transport filters uncorrelated boot noise. Only a trusted, physically attached host should use the link.

| Field | Type and use |
| --- | --- |
| `version` | Integer 1 |
| `type` | String `request`, `response` or `event` |
| `id` | Request ID of 1–32 ASCII alphanumeric characters. Echo exactly in replies, including leading zeros. Invalid or unreadable IDs produce null. |
| `method`, `params` | Requests carry a method name and an object, even when empty. |
| `result` or `error` | Responses carry a result object or a machine-readable error string. |
| `event`, `data` | Events carry a name and an object independently of request IDs. |

## Session lifecycle

1. Send `hello` with device `nexa-ui` and a list of acceptable versions. Repeat approximately every 1.5 s until accepted. Linux replies with device `nexa-linux`, selected version 1 and the available `methods`. A new hello resets subscription state and cancels pending power approval.
2. Request `system.status` about every second. A successful sample marks the backend online and refreshes the heartbeat. Optional `ping` with empty parameters returns `{"pong":true}`.
3. Other clients may use `subscribe` or `unsubscribe` with `{"event":"system.status"}`. The serial transport emits subscribed samples about once per second. The firmware relies on polling. A compatibility probe with a 3–10 digit ID may receive read-only status before hello when the daemon enables probing.
4. More than 3500 ms without a recognized update clears link readiness and stale measurements. The UI continues local work. Linux retries device lookup every second and matches the configured serial if the port changes. The firmware retries hello and status. Never retry a consequential request automatically.
5. Errors include `invalid_json`, `bad_request`, `bad_id`, `version`, `device`, `hello_required`, `bad_params`, `unknown_method`, `pending` and `too_large`. Restart the handshake after `hello_required`.

Example exchange, with a shortened capability list and illustrative samples

```jsonl
{"version":1,"id":"1","type":"request","method":"hello","params":{"device":"nexa-ui","versions":[1]}}
{"version":1,"id":"1","type":"response","result":{"device":"nexa-linux","selected":1,"methods":["hello","ping","system.status","subscribe","unsubscribe","system.power.request"]}}
{"version":1,"id":"002","type":"request","method":"system.status","params":{}}
{"version":1,"id":"002","type":"response","result":{"cpu":24.5,"ram":38.2,"temp":48.6,"disk":25.4,"network":"wlan0","ip":"","uptime_s":320,"ai_busy":false}}
{"version":1,"id":"3","type":"request","method":"subscribe","params":{"event":"system.status"}}
{"version":1,"id":"3","type":"response","result":{"subscribed":true}}
{"version":1,"type":"event","event":"system.status","data":{"cpu":18.0,"ram":38.3,"temp":null,"disk":25.4,"network":"down","ip":"","uptime_s":321,"ai_busy":false}}
```

CPU, RAM and root disk usage are numeric percentages. Temperature is Celsius or null. Network is an interface name, `down` or `unknown`. IP is an optional address string, empty when unavailable. Uptime is in seconds. The v1 C client recognizes payload fields and stores the latest telemetry. It does not maintain a general pending-request table or guarantee exactly-once execution. The integration test checks echoed IDs.

## Privileged operations and extensions

`system.power.request` accepts exactly `{"action":"restart"}` or `{"action":"shutdown"}`. After touchscreen confirmation the Linux foreground terminal requires a second, time-limited challenge. `approval: local` means pending confirmation. A service without a local terminal returns `local_tty_required`. Neither response confirms shutdown.

The daemon rejects legacy `term.*` methods. Other existing extensions for AI, audio, tasks, local files and network management are outside this monitor subset. USB identity is not authentication. Keep the host private and do not expose this protocol over a public network.

For larger binary payloads a future separate endpoint could carry a fixed header with magic, version, stream ID, sequence, length and CRC32 followed by bounded bytes. Validate size and sequence before accepting data and abort stale streams on disconnect. This is a design proposal only. Existing voice support uses base64 chunks in NDJSON.
