# Set Up Hactar Development Environment

You are helping the user set up their development environment for Hactar firmware. Work through
the stages below in order. Run shell commands with the Bash tool. Report each stage's outcome
before moving to the next. If any step fails, **stop and present the user with clearly labelled
options** rather than autonomously retrying or trying alternative approaches. Only proceed once
the user has chosen an option. Do not ask the user to run commands themselves unless device
interaction is genuinely required.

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
python3 ~/esp-idf/tools/idf_tools.py check 2>&1 | tail -5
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

If missing, tell the user what is absent and ask for confirmation before running
the platform quick-start script:

> "Shell configuration is incomplete (missing: cargo/bin, idf-get, etc.).
> The quick-start script will add the required lines to ~/.zshrc (macOS) or ~/.bashrc (Linux).
> It is idempotent — safe to re-run on an already-configured machine.
> Shall I run it now?"

Only proceed if the user confirms:
```bash
# macOS
bash etc/quick-start/macos_quick_start.sh --all-yes

# Linux
bash etc/quick-start/ubuntu_quick_start.sh -y
```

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

Environment setup is complete. You can now run `/build` to build the firmware.
