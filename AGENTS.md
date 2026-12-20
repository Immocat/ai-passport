# Repository Guidelines

## Project Structure & Module Organization

This repository is an ESP-IDF BSP and hardware demonstration for the ESP32-C3-based FoloToy AI Passport.

- `components/bsp/include/`: public BSP APIs and the hardware pin/configuration source of truth (`bsp_pins.h`).
- `components/bsp/src/`: display, button, audio, battery, and shared-I2C implementations.
- `main/`: the LVGL menu and independent `demo_*.c` hardware validation pages. New demos should implement the `enter`, `exit`, and `key` interface declared in `demo.h`.
- `sdkconfig.defaults`: reproducible target, console, LVGL, and memory defaults.
- `README.md`: wiring, known hardware traps, and the required on-device acceptance checklist.

Keep reusable hardware logic in `components/bsp`; keep board demonstration and UI behavior in `main`.

## Build, Test, and Development Commands

Use ESP-IDF 5.5.x:

```bash
get_idf553                    # Enter the repository's ESP-IDF 5.5.3 environment (if defined)
idf.py set-target esp32c3     # Configure a fresh checkout
idf.py build                  # Compile firmware and validate dependencies
idf.py flash monitor          # Flash the connected board and open logs
idf.py fullclean              # Remove generated build state when configuration is stale
```

There is no host-side automated test suite currently. Treat a clean `idf.py build` as the minimum check, then run every applicable item in the README acceptance checklist on real hardware.

### Local toolchain on this Windows machine

ESP-IDF 5.5.3 is installed locally (not on the system PATH), and the `get_idf553`
shortcut does not exist here. Installed locations:

- ESP-IDF: `C:\Espressif\frameworks\esp-idf-v5.5.3`
- Toolchain and tools: `C:\Espressif\tools` (`IDF_TOOLS_PATH=C:\Espressif`)
- ESP-IDF Python environment (Python 3.12): `C:\Espressif\python_env\idf5.5_py3.12_env`

Activate the toolchain from PowerShell before running `idf.py` or `esptool`:

```powershell
Set-Location '<repo>'
$env:MSYSTEM = $null   # required when launched from a Git Bash-derived shell
$env:IDF_TOOLS_PATH = 'C:\Espressif'
$env:IDF_PATH = 'C:\Espressif\frameworks\esp-idf-v5.5.3'
$env:IDF_PYTHON_ENV_PATH = 'C:\Espressif\python_env\idf5.5_py3.12_env'
. 'C:\Espressif\frameworks\esp-idf-v5.5.3\export.ps1'

idf.py set-target esp32c3
idf.py build
```

Notes:

- Do not run `idf_tools.py` or `export.sh` directly in Git Bash; it aborts with `MSys/Mingw is not supported` because `MSYSTEM` is set. Use PowerShell as above.
- The system default `python` is 3.14, which has no ESP-IDF environment; always set `IDF_PYTHON_ENV_PATH` to the 3.12 env above.
- Build outputs: `build/FoloToy-AI-Passport.bin` (app, offset `0x10000`), `build/bootloader/bootloader.bin` (`0x0`), and `build/partition_table/partition-table.bin` (`0x8000`).
- To create a single full-flash image for flashing at `0x0` or uploading to the browser simulator, `idf.py merge-bin` fails here because `flash_args` uses `--flash_size detect`, which esptool's `merge_bin` rejects. Run esptool directly from `build/`:

```powershell
cd build
C:\Espressif\python_env\idf5.5_py3.12_env\Scripts\python.exe -m esptool --chip esp32c3 merge_bin -o merged-binary.bin -f raw --flash_mode dio --flash_freq 80m --flash_size 4MB 0x0 bootloader/bootloader.bin 0x8000 partition_table/partition-table.bin 0x10000 FoloToy-AI-Passport.bin
```

- To flash a merged image to a connected board: `C:\Espressif\python_env\idf5.5_py3.12_env\Scripts\python.exe -m esptool --chip esp32c3 -p COMx -b 460800 write_flash 0x0 build\merged-binary.bin` (replace `COMx` with the port that appears under Device Manager → Ports after plugging in the board).
- Dida365 sync development build: the personal API token is read from Kconfig `CONFIG_DIDA365_API_TOKEN`. Set it only in the gitignored `sdkconfig` after `idf.py set-target` (source file: `<local-secrets>/dida365_api_token.txt`); never commit the token. See `docs/PLAN_DIDA365_SYNC.md` for the sync design and status.

### Browser simulator on this Windows machine

The FoloToy Passport web simulator is cloned next to this repository at
`<simulator-checkout>`
(upstream: `https://github.com/FoloToy/FoloToy-Passport-Simulator`). It emulates
the ESP32-C3 board (ST7789P3 screen, buttons, audio) in the browser; the CW2017
battery gauge and BLE are not emulated.

Run it (Node.js 20+ required):

```powershell
Set-Location '<simulator-checkout>'
npm run prepare:emulator   # only needed once, or after simulator updates
npm start
```

Open http://127.0.0.1:4190, click **上传固件** (Upload firmware), and select the
full-flash merged image from this repository (`build/merged-binary.bin` built
locally, or the prebuilt `releases/*-merged.bin`). Local uploads require the
`npm start` dev server. Keyboard controls: `↑` = UP, `↓` = DOWN, `Enter` = OK.
The uploaded firmware only lives in the browser tab; refreshing restores the
default firmware.

## Coding Style & Naming Conventions

Write C using four-space indentation and K&R-style braces, following nearby files. Use `snake_case` for functions and locals, `BSP_*` for public hardware constants, and `s_` for file-local state. Keep BSP APIs prefixed with `bsp_`; name demo entry points `demo_<feature>_<action>`. Prefer `static` for internal symbols. UI text stays English; explanatory comments may be Chinese. Preserve comments documenting hardware-specific register values and memory constraints.

## Testing Guidelines

Before submitting, build from the repository root and inspect warnings. On hardware, verify menu navigation and the affected Display, Button, Audio, or Battery page. For pin, display-rotation, codec-clock, ADC, or DMA changes, explicitly record the observed hardware result in the PR. Do not increase LVGL buffers or audio allocations without checking ESP32-C3 internal RAM usage; the board has no PSRAM.

## Commit & Pull Request Guidelines

History follows Conventional Commit-style subjects such as `feat(bsp): ...`, `feat(demo): ...`, `fix(bsp): ...`, and `docs: ...`. Keep commits focused by subsystem. Pull requests should explain the hardware/revision tested, summarize behavior changes, list build and on-device results, and include photos or screenshots for display changes. Link related issues and call out wiring, pin-map, or compatibility impacts.
