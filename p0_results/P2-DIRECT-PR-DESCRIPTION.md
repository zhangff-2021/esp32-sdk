# Draft PR: P2 Direct LiveKit Transport Vertical Slice

**Base:** `main` (or repository default branch)
**Head:** `codex/p2-direct-transport`
**Suggested title:** `P2 PoC: Direct LiveKit transport with prejoin hot track and RPC gating`

## Summary

This branch contains the device-side PoC/vertical-slice work for replacing the
gateway WebSocket audio path with a Direct LiveKit SDK transport.

It includes:

- LiveKit ESP32 SDK `v0.3.13` PoC integration on ESP-IDF 6.1 / ESP32-S3.
- `esp_capture 0.7.11` local override to avoid the `esp-sr 2.6.0` dependency conflict.
- Direct prejoin path with a silent Opus hot track.
- Three-state capturer model in the PoC app: `SILENT -> LIVE` and back to `SILENT`.
- `session_grant` / `agent_ready` contract handling, including duplicate, stale,
  wrong-session and wrong-wake guards.
- LiveKit RPC JSON ACK path and contract/host tests.
- Board/codec bring-up for the current ESP32-S3 device: ES8311 / ES7210 probe,
  I2S TDM input, record/playback smoke, AFE/WakeNet feed and peak diagnostics.
- PoC observability fields and benchmark hooks.

This is **not** a production-ready replacement for the gateway path.

## Status

**Do not merge into `main` as a production release.**

This PR should remain Draft until the runtime acceptance checklist in
`p0_results/P2-DIRECT-ACCEPTANCE-CHECKLIST.md` is complete.

Tickets `08`, `09`, `11`, `20`, `23`, and `24` remain `needs-info` in the local
issue tracker because real WakeNet-to-ready closure and several runtime paths
are still missing.

## What has been verified

- Host/contract tests: `54/54 OK`.
- ESP-IDF compile: `BUILD_OK`.
- Firmware image around `3,041,280` bytes; flashed to `COM6` with hash verified.
- Device prejoins the LiveKit room: `Room state changed: Connected`.
- Signaling and publisher connection observed around `2.7s` and `1.5s`.
- Silent hot track frames continue to be emitted before ready.
- Controlled `agent_ready` RPC can switch capturer from `SILENT` to `LIVE` when
  a valid platform-style `session_grant` is present.
- Duplicate ready returns `DUPLICATE_READY`; stale ready returns `STALE_READY`.
- Codec probe succeeds: `ES8311=0x18:ESP_OK`, `ES7210=0x40:ESP_OK`.
- Record/playback smoke succeeded in an earlier board-level verification:
  record peak/RMS/nonzero samples were non-zero, and a 440 Hz playback tone completed.
- AFE input peaks have been observed (`mic_peak` around `12289`, `ref_peak` around `32511`),
  so mic/AFE feed is not completely dead.

## Known gaps / blockers

- Real spoken wake word has not produced a reliable `W-\d+` / `wake_id` in the
  controlled 45-second window. Therefore the full real
  `WakeNet -> session_grant -> agent_ready -> LIVE` path is not yet proven.
- MQTT control plane, token handshake continuation/renewal, reconnect after token
  expiry, gateway fallback, and hangup/session-end lifecycle are not fully verified.
- Microphone behavior during speaking must be diagnosed with tighter peak/RMS logs;
  idle peak values around `120-240` do not prove speech is reaching WakeNet correctly.
- Browser workbench is not an acceptance prerequisite; production path must use real
  WakeNet plus MQTT/session grant.
- Do not use local clock differences across Windows/server/device for timing. Use
  `trace_id`, server UTC timestamps, and device monotonic timestamps as defined in
  the contract.

## Review focus

Please focus on:

- `p0_projects/p0_minimal/main/p2_transport.c`, `p2_session_grant.c`, `p1_ready.c`
  for contract handling and state transitions.
- `p0_projects/p0_minimal/main/media.c` for `SILENT/LIVE` source behavior.
- `p0_projects/p0_minimal/main/afe_wake.c` for AFE feed/fetch geometry, gains,
  diagnostics, and wake callback behavior.
- `p0_projects/p0_minimal/main/board.c` for board/codec initialization.
- Lack of any token, JWT, password, or local secret in the repository.

## Rollout / rollback

- No production rollout is proposed in this PR.
- Gateway remains the production path.
- Direct LiveKit must stay behind a feature flag.
- Rollback is to keep/flip the feature flag back to gateway and leave the LiveKit
  prejoin path disabled.

## Evidence

- `p0_results/P0-CONCLUSION.md`
- `p0_results/p0f-bench10-analysis.md`
- `.scratch/device-livekit-direct-poc/staging/p0_results/P1.5-GATE-CONCLUSION.md`
- `.scratch/device-livekit-direct-poc/staging/p0_results/P15-WAKENET-RPC-EVIDENCE.md`
- `p0_results/P2-DIRECT-ACCEPTANCE-CHECKLIST.md`
- `p0_results/WAKENET-AUDIO-DIAGNOSIS-PLAN.md`
