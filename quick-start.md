# Quick Start

Run the commands below from the Hactar repository root.

## Install the development tools

Install the STM32, ESP32, and Link build/flashing tools using the Bash quick-start
script for your platform:

```bash
# Ubuntu/Debian (prompts for sudo for packages and USB access configuration)
bash etc/quick-start/ubuntu_quick_start.sh

# macOS (install Homebrew and Xcode Command Line Tools first; run without sudo)
bash etc/quick-start/macos_quick_start.sh
```

Both scripts install ESP-IDF **v5.5.3** in `$HOME/esp-idf`, Rust via rustup (if
needed), and the prerequisites for Link's CLI, firmware, and web builds:

- Stable Rust, including `rustfmt` and Clippy
- STM32 targets: `thumbv6m-none-eabi` and `thumbv7em-none-eabihf`
- WASM target: `wasm32-unknown-unknown`
- `llvm-tools-preview`, `cargo-binutils`, `wasm-pack`, and `ldproxy`
- Native build dependencies, including Linux USB and ALSA development headers
- GDB and OpenOCD for the STM32 UI and ESP32-S3 NET chips
- Apple's Xcode/Command Line Tools libclang configured for native CTL builds on macOS

The scripts update the stable Rust toolchain and stop on installation errors.

## Installer options

Run either script with `--help` for options.

- **ESP-IDF location:** use `--esp_idf_install_path "/path/to/esp-idf"` to choose
  another installation directory. An existing checkout must be at v5.5.3.
- **All yes:** both scripts accept `-y`, `--yes`, `--all_yes`, or `--all-yes` to
  accept apt confirmations on Ubuntu and request noninteractive Homebrew setup
  on macOS. Sudo authentication may still be required.
- **Serial conflicts:** Ubuntu supports `--remove_brltty` if brltty interferes
  with serial devices.
- **Colors:** install stages use colored headings, green completion messages,
  and red errors in terminals. Set `NO_COLOR=1` to disable ANSI colors, or
  `FORCE_COLOR=1` to keep them when capturing output.

```bash
bash etc/quick-start/ubuntu_quick_start.sh -y
bash etc/quick-start/macos_quick_start.sh --all-yes
```

## Activate the environment

The installer writes shell configuration files; it cannot change the shell
that launched it. On macOS it configures Zsh in `${ZDOTDIR:-$HOME}/.zshrc`, and
also configures `.bash_profile` when your login shell is Bash. If you use a
custom Zsh configuration directory, export `ZDOTDIR` before running the
installer so it can locate that directory.

After installation, open a new terminal or reload the configuration in your
current shell:

```bash
# macOS Zsh
source "${ZDOTDIR:-$HOME}/.zshrc"

# Ubuntu/Debian Bash
source "$HOME/.bashrc"

# macOS Bash
source "$HOME/.bash_profile"
```

Run `idf-get` to activate ESP-IDF v5.5.3 before building Hactar's NET firmware.
To check that the alias is loaded, run `alias idf-get`. If it reports an unknown
alias, reload the appropriate file above. You can also activate ESP-IDF directly
with `source "$HOME/esp-idf/export.sh"` (use your custom SDK path if applicable).

For Link's Rust NET firmware, use a fresh terminal without `idf-get`:
`link/net/.cargo/config.toml` selects its own ESP-IDF version (currently v5.3.3),
which its Rust build downloads separately.

## Using Claude Code

If you are using [Claude Code](https://claude.ai/code), three slash commands are
available that guide you through each stage interactively. Run them from anywhere
inside the repository:

| Command | What it does |
|---|---|
| `/setup_env` | Checks ESP-IDF version, Python 3.12, Rust toolchain, shell config, and submodules. Asks before running the platform quick-start script if anything is missing. |
| `/build` | Activates ESP-IDF (`idf-get`) and runs `make all` to build all four firmware targets. |
| `/flash` | Detects the serial port, asks whether to flash only, configure only, or do a full configure, and runs the appropriate `make` target. |

Run them in order for a first-time setup, or individually when you only need part
of the workflow (e.g. `/build` after the environment is already configured, or
`/flash` to reflash without rebuilding).

## Build and flash

Initialize the repository submodules before building:

```bash
git submodule update --init --recursive
```

Build and flash Hactar from the repository root:

```bash
# Activate ESP-IDF and build everything
idf-get
make all

# Flash all chips (requires device connected via USB)
make flash

# Or flash individual chips
make flash-mgmt
make flash-ui
make flash-net
```

On Ubuntu/Debian, build Link's firmware, CTL, and web controller in a fresh
terminal with its Rust environment loaded:

```bash
make -C link all
```

### macOS: native CTL and libclang

CTL's native dependencies use bindgen, which loads `libclang.dylib`. The macOS
installer uses `xcrun --find clang` to locate the active Apple toolchain and
configures `LIBCLANG_PATH` to its sibling `usr/lib` directory after loading the
ESP Rust environment. It also locates the macOS SDK with `xcrun --sdk macosx
--show-sdk-path`, verifies the AudioUnit/CoreAudio headers, and sets
`COREAUDIO_SDK_PATH` plus target-specific bindgen sysroot/architecture flags.
This supports both standalone Command Line Tools and full Xcode installations.

To fix an existing installation immediately, run:

```bash
export LIBCLANG_PATH="$(dirname "$(xcrun --find clang)")/../lib"
export COREAUDIO_SDK_PATH="$(xcrun --sdk macosx --show-sdk-path)"
export BINDGEN_EXTRA_CLANG_ARGS_aarch64_apple_darwin="--target=arm64-apple-darwin -isysroot \"$COREAUDIO_SDK_PATH\""
export BINDGEN_EXTRA_CLANG_ARGS_x86_64_apple_darwin="--target=x86_64-apple-darwin -isysroot \"$COREAUDIO_SDK_PATH\""
test -f "$LIBCLANG_PATH/libclang.dylib"
# Clear the failed CoreAudio build, if you already attempted to build CTL
cargo clean --manifest-path link/ctl/Cargo.toml -p coreaudio-sys
make -C link ctl
```

To use Cargo directly, run `cargo build` from `link/ctl` with this environment.
Check `xcode-select -p` if the library or SDK headers are missing. Install
Command Line Tools with `xcode-select --install`, or select an existing Xcode
installation with `sudo xcode-select --switch /Applications/Xcode.app/Contents/Developer`.

For Link's Rust NET firmware, select Espressif's libclang by explicitly sourcing
the environment generated by espup. Build the native CTL and firmware in
separate environments:

```bash
# Native macOS CTL, using the environment configured above
LIBCLANG_PATH="$(dirname "$(xcrun --find clang)")/../lib" make -C link ctl

# UI/MGMT/NET firmware and web controller, using the ESP environment for NET
(
    source "$HOME/export-esp.sh"
    make -C link web-ctl
)
```

Re-sourcing `export-esp.sh` changes `LIBCLANG_PATH`; set it back to the Apple
toolchain's library directory before another native CTL build, or use a new
terminal. The installer writes this native default to the configured Bash/Zsh
startup files, replacing older quick-start-generated library path settings.

`AudioUnit/AudioUnit.h file not found` means Clang is not finding the macOS
framework headers; check its SDK selection and target. Bindgen's pointer-size
assertion (`left: 4`, `right: 8`)
indicates that Clang is using a 32-bit target for a 64-bit Rust host. The native
target-specific flags above set both the SDK and architecture explicitly;
they also override generic `BINDGEN_EXTRA_CLANG_ARGS` left by cross builds.
`arm64-apple-darwin` (Clang) and `aarch64-apple-darwin` (Rust) are normal names
for the same Apple Silicon target. The native flags do not apply to the
`xtensa-esp32s3-espidf` target.

## Debug with GDB

The installers provide GDB and OpenOCD for both the STM32 UI and ESP32-S3 NET
chips. See [Debugging firmware](etc/quick-start/DEBUGGING.md) for probe wiring,
debug builds, and command-by-command GDB sessions.

## Uninstall and test a fresh installation

Use the same cross-platform uninstaller on Ubuntu/Debian and macOS. Run it as
your normal user from a fresh terminal. Preview the cleanup first:

```bash
bash etc/quick-start/uninstall.sh --dry-run

# Remove the SDK, ESP tools, Link tools, and generated shell entries
bash etc/quick-start/uninstall.sh -y
```

The default cleanup removes:

- The ESP-IDF checkout at `$HOME/esp-idf` (including any local changes).
- The **entire** ESP tools/download/Python-environment directory at
  `${IDF_TOOLS_PATH:-$HOME/.espressif}`, including tools for other SDK versions.
- The `esp` Rust toolchain via `espup`, and `$HOME/export-esp.sh`.
- `cargo-binutils`, `espup`, `ldproxy`, and `wasm-pack` from Cargo.
- The STM32/WASM targets and LLVM tools component from stable Rust.
- The exact Cargo path, ESP environment, native libclang/SDK/bindgen settings,
  and `idf-get` alias lines generated by the quick-start scripts in `.bashrc`,
  `.bash_profile`, `.zshrc`, and `.zprofile`,
  including Zsh files under an exported `ZDOTDIR`.

These resources can be shared with other projects, including resources that
were already installed before quick-start. Uninstall resets them regardless of
which installer originally created them.

Use `--esp_idf_install_path "/path/to/esp-idf"` if you installed the SDK in a
custom location. `--idf-tools-path "/path/to/tools"` overrides the ESP tools
directory. The uninstaller honors `CARGO_HOME` and `RUSTUP_HOME`, so use the same
values as during installation. Also export the same `ZDOTDIR` for custom Zsh
configuration. To remove an alias already loaded in the current terminal, run
`unalias idf-get` or open a new terminal after uninstalling.

For a fuller reset, add individual options or use `--all`:

| Option | Additional cleanup |
| --- | --- |
| `--remove-system-packages` | Embedded compiler/binutils, GDB, OpenOCD, ST-Link, CMake, Ninja, ccache, and dfu-util; also Homebrew GNU Make on macOS |
| `--remove-rust` | **All** user Rust toolchains, installed crates, configuration, and caches in `CARGO_HOME`/`RUSTUP_HOME` |
| `--remove-usb-access` | On Linux, matching repository udev rules and the user's `dialout`/`plugdev` memberships |
| `--all` | All three additional cleanup options above |

System Python, Git, curl, OS libraries, Homebrew, and Xcode remain available as
base prerequisites. Package-manager dependency checks still apply; the script
does not force-remove packages required by other software or run autoremove.
Removing an installed `brltty` was an optional installation step; uninstall does
not reinstall it.

Example full toolchain reset and reinstall:

```bash
bash etc/quick-start/uninstall.sh --all --dry-run
bash etc/quick-start/uninstall.sh --all -y

# Open a fresh terminal, then choose your platform:
bash etc/quick-start/ubuntu_quick_start.sh -y
# or
bash etc/quick-start/macos_quick_start.sh -y
```

After removing Linux USB group memberships, log out and back in to refresh
them. The uninstaller supports the same all-yes aliases and ANSI color controls
as the installers. Without `-y`, it asks for confirmation; `--dry-run` never
executes cleanup commands.
