#!/usr/bin/env bash
# Shared helpers for the platform entry points. Compatible with macOS Bash 3.2.

color_blue='' color_cyan='' color_green='' color_red='' color_reset=''
# The trailing marker identifies generated settings for upgrades and cleanup.
native_libclang_line='export LIBCLANG_PATH="$(dirname "$(xcrun --find clang)")/../lib" # Hactar quick-start'
native_coreaudio_sdk_line='export COREAUDIO_SDK_PATH="$(xcrun --sdk macosx --show-sdk-path)" # Hactar quick-start'
native_bindgen_arm_line='export BINDGEN_EXTRA_CLANG_ARGS_aarch64_apple_darwin="--target=arm64-apple-darwin -isysroot \"$COREAUDIO_SDK_PATH\"" # Hactar quick-start'
native_bindgen_intel_line='export BINDGEN_EXTRA_CLANG_ARGS_x86_64_apple_darwin="--target=x86_64-apple-darwin -isysroot \"$COREAUDIO_SDK_PATH\"" # Hactar quick-start'
native_macos_lines=("$native_libclang_line" "$native_coreaudio_sdk_line" "$native_bindgen_arm_line" "$native_bindgen_intel_line")
native_macos_pattern='^export (LIBCLANG_PATH|COREAUDIO_SDK_PATH|BINDGEN_EXTRA_CLANG_ARGS_(aarch64|x86_64)_apple_darwin)=.* # Hactar quick-start$'
if [[ -z "${NO_COLOR:-}" ]] && { [[ -t 1 ]] || [[ "${FORCE_COLOR:-0}" == 1 ]]; }; then
    color_blue=$'\033[1;34m'
    color_cyan=$'\033[36m'
    color_green=$'\033[1;32m'
    color_red=$'\033[1;31m'
    color_reset=$'\033[0m'
fi

step() {
    printf '\n%s==> %s%s\n' "$color_blue" "$*" "$color_reset"
}

info() {
    printf '%s    %s%s\n' "$color_cyan" "$*" "$color_reset"
}

success() {
    printf '\n%s[OK] %s%s\n' "$color_green" "$*" "$color_reset"
}

die() {
    printf '%sError: %s%s\n' "$color_red" "$*" "$color_reset" >&2
    exit 1
}

usage() {
    printf 'Usage: bash %s [options]\n' "${0##*/}"
    printf '\n  --esp_idf_install_path PATH  ESP-IDF directory (default: $HOME/esp-idf)\n'
    printf '  -y, --yes, --all_yes, --all-yes  Accept package prompts / request noninteractive setup\n'
    if [[ "$platform" == ubuntu ]]; then
        printf '  --remove_brltty               Remove brltty to avoid serial conflicts\n'
    fi
    printf '  -h, --help                    Show this help\n'
    printf '\nColors: automatic in terminals; FORCE_COLOR=1 enables, NO_COLOR=1 disables.\n'
}

parse_options() {
    esp_path="$HOME/esp-idf"
    apt_options=()
    all_yes=false
    remove_brltty=false
    while (( $# )); do
        case "$1" in
            --esp_idf_install_path|--esp-idf-install-path)
                [[ $# -ge 2 && -n "$2" && "$2" != -* ]] || die "$1 requires a path"
                esp_path=$2
                shift 2
                ;;
            --esp_idf_install_path=*|--esp-idf-install-path=*)
                esp_path=${1#*=}
                [[ -n "$esp_path" ]] || die 'ESP-IDF path must not be empty'
                shift
                ;;
            -y|--yes|--all_yes|--all-yes)
                all_yes=true
                apt_options=(-y)
                shift
                ;;
            --remove_brltty|--remove-brltty)
                [[ "$platform" == ubuntu ]] || die "Unsupported option: $1"
                remove_brltty=true
                shift
                ;;
            -h|--help) usage; exit 0 ;;
            *) die "Unknown option: $1 (see --help)" ;;
        esac
    done
    # Keep relative paths stable even when ESP-IDF's scripts change directory.
    case "$esp_path" in
        /*) ;;
        *) esp_path="$PWD/$esp_path" ;;
    esac
}

install_esp_idf() {
    local expected_tag=v5.5.3
    local origin head_commit tag_commit

    step "ESP-IDF $expected_tag: preparing SDK checkout"
    if [[ ! -e "$esp_path" ]]; then
        info "Cloning into $esp_path"
        mkdir -p "$(dirname "$esp_path")"
        git clone --branch "$expected_tag" --recursive \
            https://github.com/espressif/esp-idf.git "$esp_path"
    fi

    [[ -e "$esp_path/.git" ]] || die "ESP-IDF path is not a Git checkout: $esp_path"
    origin=$(git -C "$esp_path" remote get-url origin)
    case "$origin" in
        https://github.com/espressif/esp-idf|https://github.com/espressif/esp-idf.git|git@github.com:espressif/esp-idf.git) ;;
        *) die "ESP-IDF checkout has an unexpected origin: $origin" ;;
    esac
    head_commit=$(git -C "$esp_path" rev-parse HEAD)
    tag_commit=$(git -C "$esp_path" rev-parse --verify "refs/tags/$expected_tag^{commit}")
    [[ "$head_commit" == "$tag_commit" ]] || die "ESP-IDF must be checked out at $expected_tag: $esp_path"

    git -C "$esp_path" submodule update --init --recursive
    step 'ESP-IDF: installing ESP32-S3 build tools'
    bash "$esp_path/install.sh" esp32s3
    step 'Debuggers: installing Espressif GDB and OpenOCD'
    python3 "$esp_path/tools/idf_tools.py" install xtensa-esp-elf-gdb openocd-esp32
}

install_link_tools() {
    cargo_bin="${CARGO_HOME:-$HOME/.cargo}/bin"
    esp_export="$HOME/export-esp.sh"
    export PATH="$cargo_bin:$PATH"

    step 'Link: installing Rust toolchains and build tools'
    if ! command -v rustup >/dev/null; then
        info 'Installing Rust via rustup'
        curl --proto '=https' --tlsv1.2 -sSf https://sh.rustup.rs | \
            sh -s -- -y --profile minimal --default-toolchain stable --no-modify-path
    fi

    info 'Installing stable Rust, STM32/WASM targets, and LLVM tools'
    rustup toolchain install stable --profile minimal --component rustfmt --component clippy
    rustup target add --toolchain stable \
        thumbv6m-none-eabi thumbv7em-none-eabihf wasm32-unknown-unknown
    rustup component add --toolchain stable llvm-tools-preview
    cargo +stable install --locked cargo-binutils espup ldproxy wasm-pack
    step 'Link: installing ESP32-S3 Xtensa Rust toolchain'
    espup install --targets esp32s3 --export-file "$esp_export"
    [[ -f "$esp_export" ]] || die "espup did not create its environment file: $esp_export"
}

append_shell_line() {
    local rc_file=$1 line=$2
    if [[ ! -f "$rc_file" ]] || ! grep -Fxq -- "$line" "$rc_file"; then
        printf '\n%s\n' "$line" >> "$rc_file"
    fi
}

configure_shell() {
    local rc_file=$1
    local export_command alias_line cargo_line esp_line reload_command shell_tmp line
    step "Shell: configuring $rc_file"
    printf -v cargo_line 'export PATH=%q:"$PATH"' "$cargo_bin"
    printf -v esp_line '[ ! -f %q ] || . %q' "$esp_export" "$esp_export"
    append_shell_line "$rc_file" "$cargo_line"
    append_shell_line "$rc_file" "$esp_line"
    if [[ "${platform:-}" == macos ]]; then
        # Replace a setting generated by an older quick-start version, keeping
        # user-defined exports and the current managed setting intact.
        if [[ -f "$rc_file" ]]; then
            shell_tmp=$(mktemp "${rc_file}.hactar.XXXXXX")
            HACTAR_NATIVE_LINES="$(printf '%s\n' "${native_macos_lines[@]}")" HACTAR_NATIVE_PATTERN="$native_macos_pattern" \
                awk 'BEGIN { count = split(ENVIRON["HACTAR_NATIVE_LINES"], lines, "\n"); for (i = 1; i <= count; i++) keep[lines[i]] = 1 }
                     $0 !~ ENVIRON["HACTAR_NATIVE_PATTERN"] || ($0 in keep)' \
                    "$rc_file" > "$shell_tmp"
            cp "$shell_tmp" "$rc_file"
            rm -f -- "$shell_tmp"
        fi
        # Native CTL builds use Apple's active toolchain. Source export-esp.sh
        # explicitly to select Espressif's libclang for Rust NET builds.
        for line in "${native_macos_lines[@]}"; do
            append_shell_line "$rc_file" "$line"
        done
    fi
    # Quote both the source path and the alias body, including paths with spaces.
    printf -v export_command '. %q' "$esp_path/export.sh"
    printf -v alias_line 'alias idf-get=%q' "$export_command"
    append_shell_line "$rc_file" "$alias_line"
    printf -v reload_command 'source %q' "$rc_file"
    success "Setup complete. Shell configuration written to $rc_file"
    info "Reload this file in the matching shell: $reload_command"
    info 'Then run idf-get before building Hactar NET firmware, or open a new terminal.'
}
