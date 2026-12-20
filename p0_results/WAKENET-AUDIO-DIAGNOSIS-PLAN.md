# WakeNet / Audio Capture Diagnosis Plan

## Goal

Find out why the PoC firmware has not reliably produced `W-\d+` / `WakeWord DETECTED`
on real speech, despite:

- codec probe succeeding,
- record/playback smoke succeeding,
- AFE peaks sometimes being high,
- prejoin/RPC/silent hot track working.

This plan is diagnostic only. Do not change the production device repository.

## Current implementation status

- Diagnostic logging was added to `p0_projects/p0_minimal/main/afe_wake.c`:
  mic/ref peak, mic/ref RMS, clipping counters, feed max microseconds,
  feed over-budget counters, and raw `wakeup_state` logs.
- The change is intentionally limited to the PoC app source.
- Compilation has **not** been verified because this Windows session blocks
  ESP-IDF/CMake/Python child processes with `PermissionError: [WinError 5]`
  on `\\.\pipe\LOCAL\...`. This is an environment issue, not yet a source error.
- Do not flash or treat this diagnostic firmware as verified until a clean build succeeds.

Second build attempt (same session):

- `idf.py build` still fails at `asyncio.create_subprocess_exec` with WinError 5.
- Direct CMake configure gets through dependency/Kconfig processing but hangs at
  `CMAKE_HAVE_LIBC_PTHREAD` / `Check if compiler accepts -pthread` because Git
  `sh.exe` emits `couldn't create signal pipe, Win32 error 5`.
- Removing Git `usr\bin` from `PATH` fixes that specific `sh.exe` error but CMake
  still stalls on compiler try-compile tests.
- Current build tree has `compile_commands.json` but lacks `CMakeFiles/rules.ninja`,
  so `ninja` cannot resume. Do not copy `rules.ninja` from another project: rule
  names are project-specific.
- No burn/flash was performed. The last verified firmware remains the previously
  pushed baseline, not this diagnostic source change.

Next command once local process permissions are restored:

```bat
set IDF_PATH=D:\work\xiaozhi-esp32\xiaozhi-esp32-main\esp-idf
set IDF_TOOLS_PATH=D:\work\xiaozhi-esp32\xiaozhi-esp32-main\tools
call %IDF_PATH%\export.bat
python %IDF_PATH%\tools\idf.py -C D:\work\livekit1\esp32-sdk-official\p0_projects\p0_minimal build
```

## Key source comparison

### Current PoC path

`p0_projects/p0_minimal/main/afe_wake.c`:

- Feed task opens `get_record_handle()` itself.
- Reads `s_feed_chunksize * 2` bytes.
- Treats `buffer[2*i]` as mic and `buffer[2*i+1]` as reference.
- Uses `AFE_WAKE_INPUT_FORMAT = "MR"`, 2 channels.
- Feeds `s_afe_iface->feed(s_afe_data, buffer)`.
- Fetch task watches `res->wakeup_state == WAKENET_DETECTED`.

`p0_projects/p0_minimal/main/board.c`:

- Powers GPIO48, sets GPIO9/44/15.
- Calls `set_codec_board_type(CONFIG_LK_EXAMPLE_CODEC_BOARD_TYPE)`.
- Uses `CODEC_I2S_MODE_TDM`, `in_use_tdm=true`.
- Probes ES8311 `0x18` and ES7210 `0x40`.

### Original device path

`H:\esp\d3-preconnect-clean\main\wake_word.c`:

- `audio_out_init(ES8311_I2C_ADDR)` is called by `wake_word_init()`.
- `feed_Task` reads through `audio_out_read_afe_input(afe_buff, input_bytes)`.
- `BSP_AFE_INPUT_FORMAT = "MR"`, `BSP_AFE_INPUT_CHANNELS = 2`.
- Uses hardware reference from ES7210 TDM slots.
- Creates two AFE handles: WAKE with WakeNet, LITE without WakeNet.
- Only accepts wake when `app_state_get() == APP_STATE_WAIT_WAKE`.
- AFE config: `AEC_MODE_FD_LOW_COST`, `aec_filter_length=4`,
  `output_playback_channel=false`.
- Feed task logs `mic_peak`, `ref_peak`, `mic_clip`, `ref_clip`, and
  `feed_max_us / over_budget`.

The PoC copied AFE parameters but not the exact `audio_out_read_afe_input()`
abstraction or application-state gating.

## Highest-probability causes

1. **TDM slot/byte layout mismatch**
   - Original device expects hardware-selected M/R slots from `audio_out_read_afe_input()`.
   - PoC assumes the first two int16 values from `esp_codec_dev_read()` are M/R.
   - If codec_dev returns slots in a different order or with padding, WakeNet receives
     wrong mic/reference channels. High peaks alone do not prove correct layout.

2. **AFE handle/model mismatch**
   - Original device uses a dedicated WAKE handle with WakeNet and a LITE handle without it.
   - PoC uses one handle from `afe_config_init(...)` and prints the model name.
   - Need to confirm logs show an actual WakeNet model, not `(none)`.

3. **No application-state gate**
   - Original only accepts detection in `APP_STATE_WAIT_WAKE`.
   - PoC accepts any detection from fetch. This should make detection easier, not harder,
     but it changes comparability with original behavior.

4. **Input gain / clipping / reference inversion**
   - Both paths use 30 dB mic and reference gain in current config.
   - Need per-speech peak/RMS/clipping logs to verify mic is not too low or clipped.

5. **Task/core timing**
   - Original: feed core 0, detect core 1, budget logs.
   - PoC: feed core 0, fetch core 1. Similar, but need `feed_max_us` and overrun
     evidence to rule out starvation.

6. **Prompt/wake model mismatch**
   - “你好小智” must be a supported wake word in the model partition actually loaded by
     the PoC. Need model name and wake word index logs.

## Step-by-step diagnosis

### Step 1 — Confirm model and geometry from boot logs

Capture serial logs from reset and record:

- `model:` lines from `afe_wake_init()`.
- `WakeNet model: ...`.
- `AFE ready: feed_chunksize=... channels=... fetch_chunksize=...`.

Expected:

- WakeNet model is present and compatible with the word being spoken.
- `channels=2`.
- Chunk size matches original device logs.

If `WakeNet model: (none)` or no model lines, stop and fix model partition/config before
debugging audio.

### Step 2 — Compare AFE geometry with original device

Run the original `d3-preconnect-clean` firmware on the same board and record:

- `AFE chunksize=... samples ... fetch=...`
- `feed_Task started ... input=MR ...`
- `AFE input MR: mic_peak=... ref_peak=... mic_clip=... ref_clip=...`

Compare with PoC `AFE ready` and `AFE stats`.

If chunksize differs, do not feed the same buffer layout blindly; align feed geometry first.

### Step 3 — Add richer per-5s audio stats to PoC

In `afe_wake.c`, expand the existing 5s stats to include:

- mic peak, mic RMS, mic clipping count;
- ref peak, ref RMS, ref clipping count;
- feed count, feed max microseconds, over-budget count;
- fetch count and detection count.

Do not log every frame. Keep one summary every 5 seconds.

Acceptance signal during speech:

- mic RMS/peak rises at least an order of magnitude over idle;
- mic is not pinned at `32760`;
- feed does not exceed its 64 ms budget;
- fetch count continues increasing.

### Step 4 — Prove channel order with a spoken sweep

With one person speaking continuously:

1. Log raw first few samples or aggregate energy per assumed channel for 2 seconds.
2. Compare `buffer[2*i]` vs `buffer[2*i+1]`.
3. Confirm the channel with speech energy is the one fed as mic to AFE.

If reference channel contains the speech and mic channel is quiet, swap channel mapping
or change codec slot selection.

### Step 5 — Bypass gain ambiguity

Temporarily test two gain settings in PoC only:

- current `30 dB / 30 dB`;
- no extra software gain or lower gain if clipping appears.

Keep the setting that gives clear non-clipped speech peaks. Do not enable a second AEC.

### Step 6 — Test with AEC disabled only as a diagnostic

Temporarily set `cfg->aec_init = false` in PoC only, flash, and speak the wake word.

Interpretation:

- If wake works with AEC off, the problem is reference channel / AEC configuration.
- If wake still fails with AEC off, the problem is mic content, model, feed timing, or
  detection handling.

This is diagnostic only. Final design must restore AEC with hardware reference.

### Step 7 — Confirm WakeNet callback path

Add a counter log for every fetch result where `wakeup_state != 0`, including raw value.

Then speak the wake word 10 times with at least 5s spacing.

Expected:

- At least one raw wake state appears.
- The callback produces a single `W-\d+` event per detection, with cooldown.

### Step 8 — Run the controlled grant/ready script

Only after Step 7 produces a real `wake_id`:

```text
python tmp/p2-contract-rpc/run_grant_ready_e2e.py
```

Then speak “你好小智” clearly in the 45s window.

Success evidence:

- script sees `W-\d+`;
- sends platform-style `session_grant`;
- sends `agent_ready`;
- device shows `SILENT -> LIVE`;
- ACK contains `ok=true`, `reason=OK`, `state=LIVE`.

## Decision tree

- **No model line / model `(none)`** → fix model partition or Kconfig first.
- **Mic peak/RMS does not rise while speaking** → board/codec/input path issue.
- **Mic rises but reference is louder or swapped** → TDM slot/channel mapping issue.
- **Mic clips constantly** → reduce gain.
- **Feed over-budget or fetch stalls** → task/core/timing issue.
- **AEC-off works but AEC-on fails** → reference channel/AEC parameter issue.
- **Raw wake state appears but no callback** → detection state/cooldown/callback bug.
- **Wake works but grant/ready fails** → contract/RPC issue, not audio.

## Do not do

- Do not fabricate `wake_id`, `session_id`, or `trace_id` for acceptance.
- Do not use browser participants as an unlimited ready source.
- Do not enable esp_capture built-in AEC while also running custom AFE AEC.
- Do not mark issues done based only on host tests or controlled RPC.
- Do not modify `H:\esp\d3-preconnect-clean` during this diagnosis.
