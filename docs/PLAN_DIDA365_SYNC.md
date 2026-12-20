# Dida365 (滴答清单 国内版) Sync — Development Plan

> Status: Draft for review
> Target branch: `feature/immo-dev` (based on `demo/cat-themed-pomodoro-timer`)
> Date: 2026-12-20
> Scope: planning only; nothing in this plan is implemented yet.

## 1. Goal

Extend the offline cat-themed Pomodoro app on FoloToy AI Passport (ESP32-C3) so that:

1. Every **completed focus countdown** is written to a durable local record store.
2. Records are synced to a Dida365 (滴答清单, China edition) account as focus
   records ("from time A to time B, focused for X"), automatically when Wi-Fi is
   available and confirmed with the user when earlier syncs failed.
3. Records are wiped locally after a confirmed sync.
4. Logging and syncing never affect the cat growth system; the cat state stays
   in its existing NVS store and remains independent.

Future flags (explicitly out of scope for v1): linking a `taskId`, using
`type=timing` instead of `pomodoro`, non-Beijing timezones.

## 2. v1 Requirements (agreed so far)

| # | Requirement |
| --- | --- |
| R1 | Only **completed focus countdowns** create records (15/25/45 min, with or without pauses). Breaks and **abandoned sessions** are never recorded or synced. |
| R2 | Record entry is written at the moment the focus countdown reaches zero, before the 3 s reward animation. Power loss during the reward animation must not lose the record and must not duplicate the reward. |
| R3 | Paused time is **not** counted as focus time. Total pause is stored and reported via Dida's `pauseDuration`. A session with pauses is still one completed record. |
| R4 | A dedicated 512 KiB flash partition (`pomo_log`) stores pending records. Partition offsets of existing partitions (`nvs`, `phy_init`, `factory`) must not move, preserving the cat NVS data. |
| R5 | Unsynced records are never silently dropped. If the partition is truly full, the oldest record is dropped with a warning. |
| R6 | After a confirmed sync, the local record is wiped completely. The cat counters in NVS (`completed_sessions`, `completed_focus_min`) are updated independently of sync. |
| R7 | If Wi-Fi is available at completion, sync automatically and show `Sync OK` / `Sync failed` on screen. If sync fails, the record stays pending. |
| R8 | When Wi-Fi becomes available and pending records exist, ask the user whether to sync them; yes syncs all pending (oldest first), no keeps them offline. |
| R9 | Dida request for v1: `type=0` (pomodoro), `startTime`/`endTime` in Beijing time (`+0800`), `duration` = active focus seconds, `pauseDuration` = total paused seconds, no `taskId`, empty `note` (field omitted). |
| R10 | Device clock is synchronized via SNTP at every boot, before the Pomodoro app can be used. Any case without a valid wall clock is dropped: no local record, no sync. |
| R11 | Logging/sync failures never block or alter timer behaviour, rewards, or the cat system. |
| R12 | Wi-Fi provisioning and Dida365 linking follow the two-QR flow seen in the reference firmware: (1) device SoftAP captive portal at `192.168.4.1` to configure 2.4 GHz Wi-Fi; (2) once online, a device LAN page/QR that starts Dida365 OAuth PKCE authorization in the phone browser and receives the callback. |

## 3. Verified Facts

### 3.1 Dida365 Open API

- Base URL: `https://api.dida365.com/open/v1`, JSON, `Authorization: Bearer <token>`
  (OAuth access token or personal "API 口令" token).
- Focus record endpoints (from the official `@suibiji/dida-cli` package):
  - `POST /focus` — create; `GET /focus?from=&to=&type=` (max 30-day range);
    `GET /focus/{id}?type=`; `POST /focus/{id}`; `DELETE /focus/{id}?type=`.
  - `type`: `0` = pomodoro, `1` = timing (count-up).
  - Create fields observed: `type`, `startTime`, `endTime`
    (`yyyy-MM-ddTHH:mm:ss+ZZZZ`), optional `taskId`, `note`, `tasks`,
    `pauseDuration` (seconds), `adjustTime` (seconds), `added`, `status`,
    `duration` (seconds), `relationType`.
  - Response `Focus` includes `id`, `type`, `startTime`, `endTime`,
    `duration`, `pauseDuration`, `adjustTime`, `status`, `etag`, etc.
  - Task `focusSummaries` report `pomoCount`, `pomoDuration` (seconds),
    `stopwatchDuration` (seconds) — i.e. pomodoro length is data-driven, not
    fixed to 25 minutes.
- OAuth (from the official CLI): authorize `https://dida365.com/oauth/authorize`,
  token `https://dida365.com/oauth/token`, PKCE S256, scopes
  `tasks:write tasks:read`, public client (no client secret in the token
  exchange), redirect `http://localhost:8766/callback`. No refresh-token flow
  observed in the CLI.
- Unknown / to verify in Phase 0 spike:
  - Whether creating a focus record with `type=0` accepts 15/45-minute durations
    and how Dida displays them in focus stats.
  - Semantics and required values of `status`, `added`, `duration`,
    `pauseDuration` (e.g. active vs wall time) for a completed pomodoro.
  - Any maximum age for `POST /focus` (only `GET /focus` is documented as
    30-day limited).
  - Whether `taskId` is truly optional server-side.
  - Token lifetime/expiry behaviour and whether refresh tokens exist.
  - Whether Dida allows a LAN-IP OAuth redirect URI whose host varies per
    network, or requires an exact pre-registered redirect URI.

### 3.2 Hardware / platform constraints

- ESP32-C3, 4 MB Flash target (4/8 MB compatible header), no PSRAM, single core.
  Current app image ~751 KB, factory partition 1500 KiB.
- No battery-backed RTC; `esp_timer` is monotonic since boot; wall clock lives
  in RAM only and is lost on power-off. HTTPS certificate validation requires a
  valid system time, so SNTP must succeed before any TLS call.
- `esp_netif_sntp` works on this chip; reference firmware uses
  `ntp.aliyun.com` and `TZ=CST-8` (POSIX), which is China Standard Time with no
  DST.
- Current partition table: `nvs` 0x9000/24 KiB, `phy_init` 0xF000/4 KiB,
  `factory` 0x10000/1500 KiB (ends 0x187000). ~2.47 MiB below 4 MB is unused.

### 3.3 Reference code

- Wi-Fi provisioning: `leo-radio/components/esp-wifi-connect` (upstream
  `78/esp-wifi-connect` v3.2.2, MIT, C++). Provides SoftAP captive portal at
  `http://192.168.4.1`, DNS hijack, multi-SSID storage in NVS namespace `wifi`
  (`ssid`, `ssid1..9`, `password`, `password1..9`), `WifiManager` (station +
  config AP) with events. Cloned at
  `<leo-radio-checkout>`.
- `leo-radio` has no Dida code; its SNTP startup (`main.cc: start_sntp_once`)
  and Wi-Fi lifecycle are the reusable references.
- The reference Dida-enabled firmware binary has no public source. Its OAuth
  implementation details (client_id, redirect_uri strategy) are unknown; if the
  `.bin` is provided we can inspect its strings to learn the redirect scheme it
  relies on.

## 4. Storage Design

### 4.1 Partition layout (custom `partitions.csv`)

| Name | Type | Offset | Size | Notes |
| --- | --- | --- | --- | --- |
| (bootloader/table) | — | 0x0 / 0x8000 | — | unchanged |
| nvs | data/nvs | 0x9000 | 0x6000 (24 KiB) | unchanged; keeps cat state |
| phy_init | data/phy | 0xF000 | 0x1000 (4 KiB) | unchanged |
| factory | app | 0x10000 | 0x1B0000 (1728 KiB) | start unchanged; enlarged for Wi-Fi/TLS growth |
| pomo_log | data/raw (0x40) | 0x1C0000 | 0x80000 (512 KiB) | new record store |

- 4 KB-aligned. Leaves ~1.75 MiB unallocated below 4 MB for future use.
- Flashing the new table+app preserves the existing NVS contents because those
  offsets do not move. Confirmed with the user.

### 4.2 Local record model

- Only pending (not yet confirmed-synced) records exist in `pomo_log`.
  Completed syncs are removed by compaction (R6).
- Fixed-size record (~48 bytes packed, little-endian) with magic, format
  version, monotonic `record_id`, `start_epoch_utc`, `end_epoch_utc`,
  `focus_seconds` (active, excluding pauses), `pause_seconds`, `pause_count`,
  `planned_minutes`, `retries`, `last_error`, `flags` (e.g. in-flight), CRC32.
  Capacity ≈ 512 KiB / 48 B ≈ 10,900 records (years at typical usage).
- Append-only ring with power-fail-safe writes (CRC-validated slots).
  Compaction removes synced records and rewrites a clean ring. If full, drop
  the oldest record (log a warning; R5).
- In-progress session data (not yet a completed record) is kept in the existing
  NVS `pomo` state blob under a version bump (v1 → v2): wall-clock start epoch,
  accumulated pause seconds/count, so a power loss mid-session (restored as
  paused by the current model) still yields accurate start time and pause totals
  on later completion. Abandoning a session discards this metadata without ever
  writing a `pomo_log` entry.
- Pause segments: v1 stores total pause seconds and count (`pauseDuration` is
  all Dida needs). Per-pause timestamps are not stored unless requested.

## 5. Time Model

- At boot: connect to saved Wi-Fi (or enter provisioning), run SNTP
  (`esp_netif_sntp`, `ntp.aliyun.com`, optional `ntp.ntsc.ac.cn` fallback),
  wait for a valid system time before allowing a Pomodoro to start. Show a
  waiting state ("Waiting for time sync"); if Wi-Fi/time never arrives, Pomo
  cannot start (R10; fallback behaviour is an open question).
- While running, durations are measured with `esp_timer` monotonic time; wall
  clock timestamps derive from the SNTP-synced clock. One SNTP sync per boot is
  enough for ±1 s accuracy over a 45-minute session; no resync per record.
- Storage/transport use UTC internally; Dida strings are formatted as
  `yyyy-MM-ddTHH:mm:ss+0800` (Beijing time, no DST).
- TLS calls require the clock to be valid; all sync paths are gated on
  "time synced".
- `startTime` = first start press (wall clock); `endTime` = completion time;
  `duration` = planned seconds minus accumulated pause seconds (active focus);
  `pauseDuration` = accumulated pause seconds.

## 6. Network, Provisioning, Auth

1. **Wi-Fi provisioning** (when no saved network connects): device starts
   SoftAP + captive portal (`192.168.4.1`), screen shows QR + instructions,
   phone picks a 2.4 GHz SSID and enters the password, device saves to NVS
   (`wifi` namespace, multi-SSID) and joins. Reuse/vendor `esp-wifi-connect`
   (MIT) or port a minimal C equivalent; decide after a RAM/flash spike.
2. **Dida365 linking** (OAuth PKCE): device serves a local page on its LAN IP
   with a QR; phone (same Wi-Fi) opens it; page/HTTP 302 goes to
   `https://dida365.com/oauth/authorize` with PKCE `S256`, `state`, scopes
   `tasks:write tasks:read`; callback on device exchanges the code at
   `https://dida365.com/oauth/token`; access token stored in NVS
   (namespace e.g. `dida_auth`). On 401/403 mark auth invalid and show the
   re-link flow.
3. **Wi-Fi availability policy**: connect on demand (boot, completion when
   pending/auth needed, and pending prompts). Keep Wi-Fi off during idle
   countdown for battery.

## 7. Sync Behaviour

- On focus completion: write record to `pomo_log` (before reward animation).
- If Wi-Fi connected, time valid, token valid:
  - `POST /open/v1/focus` with
    `{type:0, startTime, endTime, duration, pauseDuration}` (plus any required
    fields identified in Phase 0; `taskId`/`note` omitted).
  - 2xx → delete local record; show `Sync OK`.
  - Failure → keep record pending; show `Sync failed`. Classification:
    - timeout/unknown outcome → mark in-flight; before retrying, reconcile via
      `GET /focus?from=&to=&type=0` matching start/end, else retry POST;
    - 401/403 → auth invalid flag;
    - 4xx validation → record flagged rejected (kept locally, not retried
      automatically, shown in status);
    - 5xx/429/network → retry on later sync with backoff.
- Pending prompt: when Wi-Fi is connected, time synced, token valid, and
  pending records exist, show `N unsynced records. Sync to Dida365?`
  OK = sync all oldest-first; long-press OK = not now (keep offline).
  Trigger points (proposed): at boot after connect, and after a completed
  session if pending records remain; never repeatedly nag in the same
  connection.
- User confirmation, progress (`Syncing 2/5`), and result summary screens use
  the existing 3-button UI; all network work runs in a worker task and never
  blocks LVGL/audio.
- Cat system stays untouched: the existing `POMODORO_EVENT_FOCUS_COMPLETE`
  path updates `completed_sessions`/`completed_focus_min` in NVS exactly as
  today; sync is a separate consumer of the completion event.

## 8. Firmware Structure (proposed)

- `main/pomodoro_log.c/.h` — partition log: append, iterate pending, mark
  synced/remove, compact, drop-oldest; pure C, host-testable.
- `main/pomodoro_model.c` (extend) — session metadata: start epoch, pause
  accumulation; state-blob v2 migration; host-testable.
- `main/time_sync.c/.h` — SNTP + valid flag + Beijing-time formatting.
- `main/wifi_provision.c/.h` — wrapper around vendored `esp-wifi-connect`
  (or minimal portal).
- `main/dida_oauth.c/.h` — PKCE URL generation, callback handler, token
  exchange, token storage.
- `main/dida_client.c/.h` — `POST /focus` payload builder + HTTP/TLS call +
  response/error classification; pure formatting helpers host-testable.
- `main/sync_service.c/.h` — worker task and sync state machine.
- `main/demo_pomodoro.c` / `main/ui_pixel.*` — waiting/time-sync state, sync
  toasts, unsynced prompt, Wi-Fi/Dida setup screens with QR.
- `partitions.csv` + `sdkconfig.defaults` — new partition, Wi-Fi/HTTP/TLS/QR
  config. Enabling `LV_USE_QRCODE` (or a small QR encoder) for setup screens.
- Partition/log/auth NVS namespaces are separate from cat state.

## 9. Testing & Validation

- Host tests (`cc`, no ESP-IDF): log ring wrap/CRC/compaction/drop-oldest/power
  loss simulation; pause/duration math; start/end formatting `+0800`; payload
  JSON construction; sync state machine against a fake transport.
- Mock Dida server on PC (LAN) for hardware integration tests (success,
  timeout-after-accept reconcile, 401, 400, 5xx, 429).
- Browser simulator: useful for UI/log regression; SoftAP portal, real TLS and
  real Dida OAuth need real hardware.
- On-device acceptance: provisioning via phone; SNTP gating; sync at
  completion with toast; pending prompt; offline accumulate then sync;
  power-loss mid-session (resume→complete); power-loss during reward
  animation; token invalidation; partition compaction/full behavior; battery
  drain; memory/heap checks after enabling Wi-Fi+TLS+HTTP server (no PSRAM).

## 10. Implementation Phases

- **Phase 0 — API spike (PC only):** obtain a token (developer app or API
  token), exercise `POST /open/v1/focus` with curl/CLI: no `taskId`, 15/25/45
  min, `pauseDuration`, `duration`, `status`, old timestamps; confirm OAuth
  redirect URI rules and token lifetime; inspect reference `.bin` if provided.
- **Phase 1 — Partition + local log + session metadata:** custom
  `partitions.csv`, `pomodoro_log`, state-blob v2, host tests, completion hook.
- **Phase 2 — Wi-Fi provisioning + SNTP + boot gating + memory measurement.**
- **Phase 3 — Dida OAuth PKCE linking + token storage + re-link flow.**
- **Phase 4 — Dida client + sync worker + auto-sync/toast + pending prompt +
  retry/reconcile + delete-after-sync.**
- **Phase 5 — UX polish, docs, full hardware validation.**

## 11. Open Questions (need decisions)

1. **OAuth client / developer account:** full OAuth needs a registered Dida
   application (client_id + redirect URI), normally created at
   `developer.dida365.com` (free, self-service — to confirm). Are you willing
   to register one? If the redirect URI must be an exact pre-registered URL,
   a dynamic LAN device IP will not work; fallback would be a personal API
   口令 token entered via the device's local setup page (no developer account).
   Can you share the reference `.bin` path so we can inspect how it handled
   OAuth?
2. **Device UI language:** the current firmware has only Montserrat (no
   Chinese glyphs). Is English-only device text acceptable for v1 (phone web
   pages in Chinese), or do you want Chinese on the 240×320 screen too (needs
   Chinese font assets)?
3. **When Wi-Fi or SNTP fails at boot:** should Pomo be fully blocked until
   time sync succeeds (as stated), or usable without logging? Proposed:
   blocked with a clear "Waiting for Wi-Fi / time sync" screen.
4. **Pending prompt cadence:** proposed trigger points are "after Wi-Fi
   connects at boot" and "after a completion while records remain"; declining
   suppresses the prompt until the next boot/connection. OK?
5. **Setup entry point:** to re-provision Wi-Fi or re-link Dida from an
   already-configured device, add a 6th main-menu entry (e.g. "Dida") showing
   status/actions, or use a button combo on the Pomo screen?
6. **Per-pause local detail:** v1 keeps only total pause seconds + count in
   the record (no per-pause timestamps). Confirm that's enough.
