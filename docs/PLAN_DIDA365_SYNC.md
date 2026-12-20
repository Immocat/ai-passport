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

Future flags / known limitations (explicitly deferred, out of scope for v1):

- linking a `taskId` and showing task names in Chinese (will require adding
  Chinese font assets on the device screen);
- using `type=timing` instead of `pomodoro`;
- non-Beijing timezones;
- full QR-code + phone-browser-redirect OAuth authorization on the device. The
  **final firmware must support this flow** (same UX as the reference `.bin`
  the user showed); during development v1 uses a personal API token for fast
  debugging. Both auth methods stay in the design and are selected by build
  configuration.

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
| R10 | Device clock is synchronized via SNTP at every boot, before the Pomodoro app can be used. **If Wi-Fi or SNTP fails, the Pomo app is completely blocked**: the user cannot enter/start a timer, no record is created. |
| R11 | Logging/sync failures never block or alter timer behaviour, rewards, or the cat system. |
| R12 | Wi-Fi provisioning uses the SoftAP captive portal at `192.168.4.1` with a screen QR code (reference flow). Dida365 auth: **v1 development uses a personal API token** (Bearer) supplied via local build configuration (no token-entry UI); the **final build must also support the QR-code + phone-browser OAuth PKCE redirect flow** shown in the reference firmware. Both methods are kept, chosen by build configuration. |
| R13 | Device UI is **English only** for v1. Flag for later: Chinese font assets will be needed when `taskId` support / Chinese task-name display is added. (Phone-hosted config pages may still be Chinese.) |
| R14 | No re-linking / re-provisioning / settings UI in v1 (no extra main-menu entry). The API token is set at build time; there is no in-device auth flow in v1. |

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
  waiting state ("Waiting for Wi-Fi" / "Waiting for time sync"); if Wi-Fi or
  time never arrives, Pomo is completely blocked (R10).
- If Wi-Fi drops mid-session after the countdown has started, the countdown
  continues and the completed record is stored locally; it is synced later
  via the pending prompt.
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
2. **Dida365 auth (two methods kept):**
   - **v1 development (current):** personal API 口令 Bearer token (Dida web →
     Settings → Account & Security → API 口令), supplied through a gitignored
     local build configuration (Kconfig/sdkconfig, never committed) and stored
     in NVS. No OAuth page, no token-entry UI, no re-linking UI. On 401/403
     the sync fails with an auth error and records stay pending; recovery is
     updating the token config and reflashing.
   - **Final firmware:** the QR + phone-browser OAuth PKCE flow from the
     reference `.bin`: device is on home Wi-Fi and serves a local LAN page with
     a QR; phone scans it and is redirected to
     `https://dida365.com/oauth/authorize` (PKCE `S256`, `state`, scopes
     `tasks:write tasks:read`); Dida redirects back to the device callback;
     device exchanges the code at `https://dida365.com/oauth/token`; access
     token stored in NVS. Requires registering a Dida developer app
     (`client_id` + redirect URI) — see open questions.
   - Both methods end up as `Authorization: Bearer <token>` for API calls; a
     build-time switch selects token-source (config/NVS API token vs OAuth
     token from NVS).
3. **Wi-Fi availability policy:** Wi-Fi is mandatory for Pomo. At boot the
   device connects to saved Wi-Fi and runs SNTP; if no saved network connects
   it shows the `192.168.4.1` provisioning portal. Wi-Fi may be turned off
   during idle countdown for battery (or kept on — Phase 2 decision).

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
  pending records exist, show `1 unsynced record. Sync to Dida365?` /
  `N unsynced records. Sync to Dida365?` OK = sync all oldest-first;
  long-press OK = not now (keep offline).
  Confirmed trigger points:
  1. **Boot-after-connect:** after boot Wi-Fi+SNTP succeed, pending records
     exist (e.g. from a previous failed sync or a mid-session Wi-Fi drop), and
     the prompt was not already declined for this connection.
  2. **After-completion-while-pending:** a focus session completes and, after
     the automatic sync attempt, one or more records remain unsynced.
  Declining suppresses the prompt until the next boot / next Wi-Fi connection;
  with zero pending records no prompt is ever shown.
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
- `main/dida_auth.c/.h` — active auth provider abstraction: API-token source
  (build config → NVS) for v1; OAuth token stored in NVS later.
- `main/dida_oauth.c/.h` (final-firmware phase, not in initial dev build) —
  PKCE URL generation, callback handler, token exchange, device local page
  with QR for the browser-redirect authorization flow.
- `main/dida_client.c/.h` — `POST /focus` payload builder + HTTP/TLS call +
  response/error classification; pure formatting helpers host-testable.
- `main/sync_service.c/.h` — worker task and sync state machine.
- `main/demo_pomodoro.c` / `main/ui_pixel.*` — blocked waiting states
  (Wi-Fi/time), sync toasts, unsynced prompt, first-boot Wi-Fi provisioning
  screen with QR; OAuth QR screen deferred to the OAuth phase.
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

- **Phase 0 — API spike (PC only):** using the user's personal API token
  (never committed), exercise `POST /open/v1/focus` with curl/CLI: no `taskId`,
  15/25/45 min, `pauseDuration`, `duration`, `status`, old timestamps; confirm
  token lifetime; inspect reference `.bin` if provided.
- **Phase 1 — Partition + local log + session metadata:** custom
  `partitions.csv`, `pomodoro_log`, state-blob v2, host tests, completion hook.
- **Phase 2 — Wi-Fi provisioning + SNTP + blocked-Pomo gating + memory
  measurement.**
- **Phase 3 — Auth v1 (API token):** token from local build config into NVS,
  Bearer header, 401/403 handling. No auth UI.
- **Phase 4 — Dida client + sync worker + auto-sync/toast + pending prompt +
  retry/reconcile + delete-after-sync.**
- **Phase 5 — Final OAuth authorization:** implement/verify the QR +
  phone-browser OAuth PKCE redirect flow as a build option, keeping API-token
  mode; requires the developer app / redirect URI decision and hardware test.
- **Phase 6 — Docs, UX polish, full hardware validation.**

## 11. Decisions & Remaining Open Questions

### Resolved (2026-12-20)

- **Auth strategy:** v1 development uses a personal API token (Bearer),
  supplied from local build configuration; final firmware must also support
  the QR-code + phone-browser OAuth PKCE authorization flow shown in the
  reference `.bin`. Both stay in the design.
- **Device UI language:** English only for v1; later flag: Chinese font assets
  needed when `taskId` / Chinese task names are added.
- **Wi-Fi/SNTP failure:** fully block the Pomodoro app; it must not proceed.
- **Re-linking / setup entry:** none in v1; token comes from build config, no
  extra menu entry.
- **Per-pause local detail:** v1 stores total pause seconds + count only.
- **Pending prompt cadence:** confirmed — prompt at boot-after-connect and
  after-completion-while-pending (Section 7), declining suppresses prompts
  until the next boot / Wi-Fi connection.

### Still open

1. **Final OAuth (Phase 5, not blocking dev):** register a Dida developer app
   to obtain `client_id` and decide the redirect URI strategy for the device's
   LAN page; sharing the reference `.bin` path would let us inspect how that
   firmware solved the redirect.
2. **Phase 0 test token:** the user creates a personal API 口令 in Dida365 web
   settings (Account & Security → API 口令) and places it in a local file
   outside the repository (never committed) for development use.
