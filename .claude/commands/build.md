# Build Hactar Firmware

You are helping the user build Hactar firmware. Run shell commands with the Bash tool.
Report each stage's outcome before moving to the next. If any step fails, **stop and present
the user with clearly labelled options** rather than autonomously retrying or trying alternative
approaches. Only proceed once the user has chosen an option.

---

## Stage 1 — Detect repo root

```bash
git rev-parse --show-toplevel
```

Set REPO_ROOT to that path.

---

## Stage 2 — Activate ESP-IDF and build

On macOS, ensure Python 3.12 is first in PATH before activating ESP-IDF, otherwise
`export.sh` looks for the wrong venv (`idf5.5_py3.14_env` instead of `idf5.5_py3.12_env`):

```bash
# macOS only — prepend Python 3.12
python_prefix=$(brew --prefix python@3.12)
export PATH="$python_prefix/libexec/bin:$PATH"
```

Then activate and build:

```bash
cd "$REPO_ROOT"
source ~/esp-idf/export.sh   # activates ESP-IDF v5.5.3 for this session (idf-get is a shell alias and won't work in subshells)
make all
```

`make all` builds four targets in dependency order:
- `link/ctl` — Rust-based control CLI (native binary)
- `link/mgmt` — Rust firmware for STM32F072 management chip
- `firmware/ui` — C++ firmware for STM32F405 UI chip (CMake)
- `firmware/net` — C++ firmware for ESP32-S3 network chip (ESP-IDF)

If the build fails, show the last 40 lines of output and present the user with clearly labelled
options (e.g. fix the issue, skip this target, abort). Common issues:
- `AudioUnit.h not found` or `pointer-size assertion` → `LIBCLANG_PATH`/`COREAUDIO_SDK_PATH`
  not set; source `~/.zshrc` and confirm the Hactar quick-start lines are present.
- `idf.py` not found or `No module named 'click'` → ESP-IDF not activated; run
  `source ~/esp-idf/export.sh` first. If `~/esp-idf` is missing, run `/setup_env`.
- Submodule source files missing → run `git submodule update --init --recursive`.
- Cargo lock conflicts → run `cargo +stable update` in the failing crate's directory.

---

Build complete. You can now run `/flash` to flash the firmware to a device.
