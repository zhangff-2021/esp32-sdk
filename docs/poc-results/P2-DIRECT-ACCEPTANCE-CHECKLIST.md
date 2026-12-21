# P2 Direct LiveKit Acceptance Checklist

This checklist is the gate for taking the Direct LiveKit branch out of Draft
and closer to production. It is also the source for keeping issues `08`, `09`,
`11`, `20`, `23`, and `24` as `needs-info` until evidence exists.

## Status rule

A ticket may be marked `done` only when the corresponding real-device or
platform evidence below is recorded with timestamps, `trace_id`, and relevant
logs. Host tests and static contract checks alone are not enough.

## A. Build and firmware hygiene

- [x] ESP-IDF 6.1 / ESP32-S3 build succeeds.
- [x] Host/contract tests pass (`54/54` after current fixes).
- [x] Firmware flashed to `COM6`, hash verified.
- [x] Token, JWT, password, serial logs, and build outputs are not committed.
- [ ] Final PR diff contains no accidental unrelated workspace changes.

## B. Prejoin and silent hot track — issue 23

- [x] Device joins room before wake: `Room state changed: Connected`.
- [x] Capturer starts as `SILENT`.
- [x] Silent hot track frames continue to be emitted.
- [ ] Track SID / publisher track is confirmed visible to the SFU.
- [ ] A controlled subscriber can subscribe and receive silent frames.
- [ ] Restart uses same `room` and `identity`.
- [ ] Cache validity rules are proven: 12h background refresh, 13h hard expiry,
      missing/invalid fields rejected.
- [ ] Long idle period after prejoin remains stable: no memory leak, no stack
      high-water regression, no disconnect loop.

## C. WakeNet — issues 08/11/20

- [x] Codecs probe OK: `ES8311=0x18`, `ES7210=0x40`.
- [x] Record/playback smoke succeeded in board-level test.
- [x] AFE input peak observed during at least one run.
- [ ] Speaking “你好小智” reliably produces `W-\d+` / `WakeWord DETECTED`.
- [ ] Wake callback creates a wake event with `wake_id` and device monotonic timestamp.
- [ ] Repeated wake words do not produce duplicate wake events inside cooldown.
- [ ] AFE stats during speech show clear mic energy rise over idle baseline.
- [ ] No double AEC: SDK-side AFE and esp_capture built-in AEC are not both active.

## D. Session grant / dispatch / ready — issues 14/15/24

- [ ] Real WakeNet wake publishes MQTT wake with `device_id + wake_id` idempotency key.
- [ ] Platform returns `platform/{device_id}/session/grant` with required fields:
      `session_id`, `dispatch_id`, `room`, `identity`, `expires_at`, `trace_id`.
- [ ] Device rejects RPC ready before a valid grant exists.
- [ ] Platform dispatches exactly one agent job to the same room.
- [ ] Agent sends ready only after model is ready to receive audio.
- [ ] Ready payload includes `session_id`, `wake_id`, `room`, `dispatch_id`,
      `job_id`, `agent_identity`, model-ready time, and `trace_id`.
- [ ] Valid ready switches `SILENT -> LIVE`.
- [ ] Duplicate ready returns `DUPLICATE_READY` and does not re-switch.
- [ ] Stale ready returns `STALE_READY` and does not switch.
- [ ] Wrong session / wrong wake / wrong room / unauthorized caller are rejected.
- [ ] MQTT ready mirror is logged only and never triggers state transition.

## E. Audio end-to-end

- [ ] After LIVE, real mic speech reaches LiveKit/publisher track.
- [ ] Subscriber/agent hears clean speech with no double-AEC artifacts.
- [ ] Agent response audio is received and played through speaker.
- [ ] Playback does not cause the device mic path to feed speaker echo into agent.
- [ ] Hangup or session end returns capturer to `SILENT` while keeping the room.
- [ ] No audio is forwarded before ready.

## F. Token / reconnect — issue 16

- [ ] Handshake direct branch returns stable `room`, `identity`, `endpoint`, and token.
- [ ] Token cache uses `expires_in=43200`, 13h hard cap, 12h background refresh.
- [ ] Token grant path renews without changing room/identity.
- [ ] Actual token expiry recovery reconnects to the same room.
- [ ] Agent re-subscribes after reconnect.
- [ ] Old/late ready after reconnect is ignored.
- [ ] MQTT ACL verified: device publishes only its own topics and subscribes only
      allowed downlink topics.

## G. Hangup and slot release — issue 17

- [ ] User hangup ends agent/job/S2S session.
- [ ] Device returns to `SILENT` and keeps room/hot track.
- [ ] Concurrent slot is released; ten consecutive calls do not leak slots.
- [ ] Agent timeout / abnormal end / explicit session-end all take the same cleanup path.
- [ ] Trace and logs show session end reason and room-retention state.

## H. Gateway fallback — issue 26

- [ ] Feature flag can select gateway vs Direct LiveKit.
- [ ] Direct connect failure falls back to gateway.
- [ ] Token failure falls back to gateway.
- [ ] Ready timeout falls back to gateway.
- [ ] Gateway production path is not broken after flipping back.
- [ ] Fallback reason and `trace_id` are logged.

## I. Timing and observability

- [ ] All timing uses `trace_id` and per-hop monotonic/server timestamps.
- [ ] No cross-device wall-clock subtraction is used in reports.
- [ ] Metrics cover: wake, grant, dispatch assigned, agent ready, model first audio,
      device LIVE switch, hangup.
- [ ] Ten consecutive wake/talk/hangup cycles are recorded and reviewed.
- [ ] Current known reference: `CreateDispatch -> assigned` p50/p95 `202ms`;
      `CreateDispatch -> output_audio.started` p50 `543ms`, p95 `586ms`.

## Gate decision

Only after all required boxes are checked may the Draft PR be marked ready for
review/merge consideration. Until then the correct status is:

`P2 vertical slice implemented; runtime acceptance incomplete; keep gateway as production path.`
