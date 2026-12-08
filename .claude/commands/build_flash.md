# Build and Flash Hactar Firmware

You are helping the user build, flash, and configure a Hactar device. Work through the
stages below in order. Run shell commands with the Bash tool. Report each stage's outcome
before moving to the next. If any step fails, diagnose the error and fix it before
continuing — do not ask the user to run commands themselves unless device interaction
(physical USB connection, bootloader buttons) is genuinely required.

---

## Stage 1 — Detect platform and repo root

```bash
uname -s          # Darwin = macOS, Linux = Ubuntu/Debian
git rev-parse --show-toplevel   # repo root; run all subsequent commands from here
```

Set REPO_ROOT to that path.

---

## Stage 2 — Check and set up the development environment

Run each check below. If a check fails, run the corresponding fix, then re-check before
continuing.

### 2a. ESP-IDF at v5.5.3

```bash
git -C "$HOME/esp-idf" describe --tags 2>/dev/null || echo "MISSING"
```

**If missing or wrong version:**
- If `~/esp-idf` does not exist or is not a Git repo, run the platform quick-start
  script (see 2e) — it will clone and install everything.
- If `~/esp-idf` exists at a different version:
  ```bash
  git -C ~/esp-idf fetch --tags
  git -C ~/esp-idf checkout v5.5.3
  git -C ~/esp-idf submodule update --init --recursive --jobs 8
  ```
  Then re-run the ESP-IDF installer (see 2c).

### 2b. Python 3.12 in PATH (macOS only)

On macOS, ESP-IDF's virtual environment is built against Homebrew Python 3.12.
If the wrong Python version is first in PATH, `idf-get` fails with a missing venv error
(e.g. looking for `idf5.5_py3.14_env` instead of `idf5.5_py3.12_env`).

```bash
python3 --version          # must be 3.12.x
brew --prefix python@3.12  # get the prefix
```

**If `python3` is not 3.12.x:**
```bash
brew list --versions python@3.12 || brew install python@3.12
python_prefix=$(brew --prefix python@3.12)
export PATH="$python_prefix/libexec/bin:$PATH"
```

In `~/.zshrc`, the `python@3.12` prefix line must appear **before** the ESP-IDF lines.
Check with `grep -n "python@3.12\|libexec/bin" ~/.zshrc`. If missing, add it before the
`export PATH=.../.cargo/bin` line.

Also confirm the matching venv exists:
```bash
ls ~/.espressif/python_env/ | grep idf5.5   # expect idf5.5_py3.12_env
```
If only a different Python version's venv exists, re-run the ESP-IDF installer (2c)
with 3.12 active in PATH.

### 2c. ESP-IDF tools installed

```bash
python3 ~/esp-idf/tools/idf_tools.py check --targets esp32s3 2>&1 | tail -5
```

**If tools are missing:**
```bash
# macOS: ensure Python 3.12 is in PATH first
python_prefix=$(brew --prefix python@3.12)
export PATH="$python_prefix/libexec/bin:$PATH"

bash ~/esp-idf/install.sh esp32s3
python3 ~/esp-idf/tools/idf_tools.py install xtensa-esp-elf-gdb openocd-esp32
```

### 2d. Rust toolchain and targets

```bash
rustup toolchain list | grep -E "^(stable|esp)"
rustup target list --installed --toolchain stable
cargo +stable install --list 2>/dev/null | grep -E "^(cargo-binutils|espup|ldproxy|wasm-pack)"
```

Required targets: `thumbv6m-none-eabi`, `thumbv7em-none-eabihf`, `wasm32-unknown-unknown`
Required crates: `cargo-binutils`, `espup`, `ldproxy`, `wasm-pack`
Required toolchain: `esp` (Xtensa, installed by espup)

**If missing:**
```bash
rustup toolchain install stable --profile minimal --component rustfmt --component clippy
rustup target add --toolchain stable thumbv6m-none-eabi thumbv7em-none-eabihf wasm32-unknown-unknown
rustup component add --toolchain stable llvm-tools-preview
cargo +stable install --locked cargo-binutils espup ldproxy wasm-pack
```

If `esp` toolchain is missing:
```bash
espup install --targets esp32s3 --export-file "$HOME/export-esp.sh"
```

### 2e. Shell configuration

Check that the required lines are present in the shell rc file:
- **macOS:** `~/.zshrc` (and `~/.bash_profile` if the login shell is Bash)
- **Linux:** `~/.bashrc`

```bash
grep -c "cargo/bin\|export-esp\|idf-get\|Hactar quick-start" ~/.zshrc 2>/dev/null || \
grep -c "cargo/bin\|export-esp\|idf-get" ~/.bashrc 2>/dev/null
```

If missing, run the platform quick-start script:
```bash
# macOS
bash etc/quick-start/macos_quick_start.sh --all-yes

# Linux
bash etc/quick-start/ubuntu_quick_start.sh -y
```

This is idempotent — safe to re-run on an already-configured machine.

**After running the quick-start script on macOS**, verify the Python 3.12 line is in
`~/.zshrc` before the cargo/ESP lines. If it is not, add it:
```bash
python_prefix=$(brew --prefix python@3.12)
# prepend this line before the cargo PATH line in ~/.zshrc:
# export PATH="<prefix>/libexec/bin:$PATH"
```

### 2f. Activate the environment for this session

```bash
source ~/.zshrc   # macOS
source ~/.bashrc  # Linux
```

Confirm the `idf-get` alias is defined: `alias idf-get`

---

## Stage 3 — Initialize submodules

```bash
cd "$REPO_ROOT"
git submodule status --recursive | grep "^-" | head -5
```

If any submodule is uninitialized (line starts with `-`):
```bash
git submodule update --init --recursive
```

---

## Stage 4 — Activate ESP-IDF and build

```bash
cd "$REPO_ROOT"
idf-get          # activates ESP-IDF v5.5.3 for this session
make all
```

`make all` builds four targets in dependency order:
- `link/ctl` — Rust-based control CLI (native binary)
- `link/mgmt` — Rust firmware for STM32F072 management chip
- `firmware/ui` — C++ firmware for STM32F405 UI chip (CMake)
- `firmware/net` — C++ firmware for ESP32-S3 network chip (ESP-IDF)

If the build fails, show the last 40 lines of output and diagnose before retrying.
Common issues:
- `AudioUnit.h not found` or `pointer-size assertion` → `LIBCLANG_PATH`/`COREAUDIO_SDK_PATH`
  not set; source `~/.zshrc` and confirm the Hactar quick-start lines are present.
- `idf.py` not found → ESP-IDF not activated; run `idf-get` first.
- Submodule source files missing → Stage 3 was skipped; run
  `git submodule update --init --recursive`.
- Cargo lock conflicts → run `cargo +stable update` in the failing crate's directory.

---

## Stage 5 — Flash and configure

Ask the user which mode they want:

> **Option A — Full configure (recommended for a fresh device)**
> Flashes all chips, sets firmware version, then applies all device configuration
> including channels, AI, relay URL, and optionally WiFi.
>
> **Option B — Flash only**
> Flash all chips without changing device configuration.
>
> **Option C — Configure only**
> Apply device configuration to an already-flashed device (no firmware update).

### Option A: full_configure

Confirm the device is connected, then ask for WiFi credentials:

```
Please connect the Hactar device via USB, then press Enter.
Do you want to configure WiFi? If yes, provide the SSID and password.
```

If the user provides WiFi credentials:
```bash
cd "$REPO_ROOT"
make full_configure wifi_ssid='<ssid>' wifi_password='<password>'
```

If no WiFi (configure later):
```bash
cd "$REPO_ROOT"
make full_configure
```

`full_configure` runs in this order:
1. `flash-mgmt` — flash management chip
2. `set_version_17` — set firmware version
3. `flash-ui` — flash UI chip
4. `flash-net` — flash NET chip (~4 minutes)
5. `configure` — push all device settings via CTL

### Option B: flash only

```bash
cd "$REPO_ROOT"
make flash
```

Runs `flash-mgmt`, `flash-ui`, `flash-net` in sequence.

### Option C: configure only

Ask for WiFi credentials if needed, then:
```bash
cd "$REPO_ROOT"
make configure                                          # no WiFi
make configure wifi_ssid='<ssid>' wifi_password='<password>'   # with WiFi
```

`configure` pushes:
- Firmware version 17
- UI sframe key
- NET audio and chat channel config
- NET AI config (audio, command, query endpoints)
- Relay URL: `moq://frontline.m10x.org:33435`
- Language: `en-US`
- WiFi credentials (if provided)

To add WiFi later without reflashing:
```bash
link/ctl/target/release/ctl net wifi add '<ssid>' '<password>'
```

---

## Stage 6 — Verify

After flashing and configuring, check the LED status to confirm the device is working:

| LED 1 (Power/Network) | Meaning |
|---|---|
| Solid Blue | Everything OK (WiFi + MoQ + Relay + AI connected) |
| Pulsing Blue | Connecting/searching |
| Pulsing Orange | WiFi OK but MoQ not connected |
| Blinking Orange | Network error (bad credentials or no WiFi in range) |
| Solid Red | Unprogrammed |
| Blinking Red | Hardware/firmware failure |

If the device shows a failure state, offer to open a serial monitor for diagnostics:
```bash
make run-ctl   # interactive CTL session from repo root
```
