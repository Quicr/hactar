#!/usr/bin/env bash
set -euo pipefail

script_dir=$(CDPATH= cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
# shellcheck source=common.sh
source "$script_dir/common.sh"

usage() {
    printf 'Usage: bash %s [options]\n' "${0##*/}"
    printf '\nRemove the quick-start SDK, ESP tools, Link tools, and generated shell entries.\n'
    printf '\n  --esp_idf_install_path PATH  SDK checkout (default: $HOME/esp-idf)\n'
    printf '  --idf-tools-path PATH        ESP tools/cache (default: $IDF_TOOLS_PATH or $HOME/.espressif)\n'
    printf '  --remove-system-packages     Also uninstall embedded toolchain/debug/build packages\n'
    printf '  --remove-rust                Also remove ALL user Rust toolchains, crates, and caches\n'
    printf '  --remove-usb-access          Also remove matching udev rules and USB groups (Linux)\n'
    printf '  --all                        Enable all three removal options above\n'
    printf '  --dry-run                    Show cleanup without changing anything\n'
    printf '  -y, --yes, --all_yes, --all-yes  Skip confirmation / accept apt prompts\n'
    printf '  -h, --help                   Show this help\n'
    printf '\nUses the same ANSI color controls as the installers. Run from a fresh terminal.\n'
}

esp_path="$HOME/esp-idf"
idf_tools_path="${IDF_TOOLS_PATH:-$HOME/.espressif}"
cargo_home="${CARGO_HOME:-$HOME/.cargo}"
rustup_home="${RUSTUP_HOME:-$HOME/.rustup}"
dry_run=false
all_yes=false
remove_system_packages=false
remove_rust=false
remove_usb_access=false
while (( $# )); do
    case "$1" in
        --esp_idf_install_path|--esp-idf-install-path|--idf-tools-path)
            [[ $# -ge 2 && -n "$2" && "$2" != -* ]] || die "$1 requires a path"
            case "$1" in
                --idf-tools-path) idf_tools_path=$2 ;;
                *) esp_path=$2 ;;
            esac
            shift 2
            ;;
        --esp_idf_install_path=*|--esp-idf-install-path=*) esp_path=${1#*=}; shift ;;
        --idf-tools-path=*) idf_tools_path=${1#*=}; shift ;;
        --remove-system-packages) remove_system_packages=true; shift ;;
        --remove-rust) remove_rust=true; shift ;;
        --remove-usb-access) remove_usb_access=true; shift ;;
        --all) remove_system_packages=true; remove_rust=true; remove_usb_access=true; shift ;;
        --dry-run) dry_run=true; shift ;;
        -y|--yes|--all_yes|--all-yes) all_yes=true; shift ;;
        -h|--help) usage; exit 0 ;;
        *) die "Unknown option: $1 (see --help)" ;;
    esac
done

case "$(uname -s)" in
    Linux) platform=ubuntu ;;
    Darwin) platform=macos ;;
    *) die 'Supported platforms are Ubuntu/Debian Linux and macOS' ;;
esac
(( EUID != 0 )) || die 'Run this script as your normal user, without sudo'

absolute_path() {
    local path=$1
    [[ -n "$1" && "$1" != *$'\n'* ]] || die 'Cleanup paths must be nonempty and contain no newlines'
    while [[ "$path" != / && "$path" == */ ]]; do
        path=${path%/}
    done
    case "$path" in
        /*) printf '%s\n' "$path" ;;
        *) printf '%s/%s\n' "$PWD" "$path" ;;
    esac
}

esp_path=$(absolute_path "$esp_path")
idf_tools_path=$(absolute_path "$idf_tools_path")
cargo_home=$(absolute_path "$cargo_home")
rustup_home=$(absolute_path "$rustup_home")
export CARGO_HOME="$cargo_home" RUSTUP_HOME="$rustup_home"
export PATH="$cargo_home/bin:$PATH"

# Check all directory deletions before making any changes, including in dry-run.
validate_removal_path() {
    local path=$1 canonical home_real repo_real
    [[ ! -L "$path" ]] || die "Cleanup path is a symlink; supply its real directory explicitly: $path"
    [[ -e "$path" ]] || return 0
    [[ -d "$path" ]] || die "Expected a directory: $path"
    canonical=$(CDPATH= cd -- "$path" && pwd -P)
    home_real=$(CDPATH= cd -- "$HOME" && pwd -P)
    repo_real=$(CDPATH= cd -- "$script_dir/../.." && pwd -P)
    case "$canonical" in
        /|/bin|/boot|/dev|/etc|/home|/lib|/lib64|/opt|/proc|/root|/run|/sbin|/srv|/sys|/tmp|/usr|/var|/Users|/Applications|/Library|/System|/Volumes)
            die "Refusing to remove a system directory: $canonical" ;;
    esac
    [[ "$home_real/" != "$canonical/"* && "$repo_real/" != "$canonical/"* ]] || \
        die "Refusing to remove the home/repository directory or an ancestor: $canonical"
}

validate_removal_path "$esp_path"
validate_removal_path "$idf_tools_path"
if [[ -d "$esp_path" ]]; then
    [[ -e "$esp_path/.git" ]] || die "SDK path is not a Git checkout: $esp_path"
    origin=$(git -C "$esp_path" remote get-url origin)
    case "$origin" in
        https://github.com/espressif/esp-idf|https://github.com/espressif/esp-idf.git|git@github.com:espressif/esp-idf.git) ;;
        *) die "SDK path is not an Espressif ESP-IDF checkout: $esp_path" ;;
    esac
fi
if [[ -d "$idf_tools_path" ]]; then
    [[ -e "$idf_tools_path/idf-env.json" || -d "$idf_tools_path/tools" || \
       -d "$idf_tools_path/python_env" || -d "$idf_tools_path/dist" ]] || \
        die "ESP tools path has no recognizable ESP-IDF tool/cache directories: $idf_tools_path"
fi
if "$remove_rust"; then
    validate_removal_path "$cargo_home"
    validate_removal_path "$rustup_home"
fi

run() {
    printf '%s    $' "$color_cyan"
    printf ' %q' "$@"
    printf '%s\n' "$color_reset"
    if ! "$dry_run"; then
        "$@"
    fi
}

step 'Uninstall: selected cleanup'
info "ESP-IDF checkout: $esp_path"
info "ESP tools and caches (including other SDK versions): $idf_tools_path"
info "Remove system packages: $remove_system_packages; remove all Rust: $remove_rust; remove USB access: $remove_usb_access"
if ! "$all_yes" && ! "$dry_run"; then
    read -r -p 'Remove these tools and generated shell entries? [y/N] ' answer || answer=''
    case "$answer" in
        y|Y|yes|YES) ;;
        *) info 'Uninstall cancelled.'; exit 0 ;;
    esac
fi

step 'Shell: removing quick-start entries'
printf -v cargo_line 'export PATH=%q:"$PATH"' "$cargo_home/bin"
printf -v esp_line '[ ! -f %q ] || . %q' "$HOME/export-esp.sh" "$HOME/export-esp.sh"
printf -v export_command '. %q' "$esp_path/export.sh"
printf -v alias_line 'alias idf-get=%q' "$export_command"
shell_tmp=''
trap '[[ -z "$shell_tmp" ]] || rm -f -- "$shell_tmp"' EXIT
shell_files=("$HOME/.bashrc" "$HOME/.bash_profile" "$HOME/.zshrc" "$HOME/.zprofile")
if [[ -n "${ZDOTDIR:-}" && "$ZDOTDIR" != "$HOME" ]]; then
    shell_files+=("$ZDOTDIR/.zshrc" "$ZDOTDIR/.zprofile")
fi
for rc_file in "${shell_files[@]}"; do
    [[ -f "$rc_file" ]] || continue
    info "Remove exact quick-start entries from $rc_file"
    if ! "$dry_run"; then
        shell_tmp=$(mktemp "${rc_file}.hactar.XXXXXX")
        HACTAR_CARGO_LINE="$cargo_line" HACTAR_ESP_LINE="$esp_line" HACTAR_ALIAS_LINE="$alias_line" \
            HACTAR_NATIVE_PATTERN="$native_macos_pattern" \
            awk '$0 != ENVIRON["HACTAR_CARGO_LINE"] && $0 != ENVIRON["HACTAR_ESP_LINE"] && $0 != ENVIRON["HACTAR_ALIAS_LINE"] && $0 !~ ENVIRON["HACTAR_NATIVE_PATTERN"]' \
                "$rc_file" > "$shell_tmp"
        cp "$shell_tmp" "$rc_file"
        rm -f -- "$shell_tmp"
        shell_tmp=''
    fi
done

step 'Link: removing Rust tools'
if "$remove_rust"; then
    if command -v rustup >/dev/null; then
        run rustup self uninstall -y
    fi
    # Also remove downloaded crate caches/configuration for a full Rust reset.
    run rm -rf -- "$cargo_home" "$rustup_home"
elif command -v rustup >/dev/null; then
    toolchains=$(rustup toolchain list)
    has_esp=false
    has_stable=false
    while read -r toolchain rest; do
        case "$toolchain" in
            esp) has_esp=true ;;
            stable-*) has_stable=true ;;
        esac
    done <<< "$toolchains"
    if "$has_esp"; then
        if command -v espup >/dev/null; then
            run espup uninstall
        else
            run rustup toolchain uninstall esp
        fi
    fi
    if "$has_stable"; then
        installed_crates=$(cargo +stable install --list)
        for crate in cargo-binutils espup ldproxy wasm-pack; do
            if [[ "$installed_crates" == "$crate v"* || "$installed_crates" == *$'\n'"$crate v"* ]]; then
                run cargo +stable uninstall "$crate"
            fi
        done
        installed_targets=$(rustup target list --toolchain stable --installed)
        for target in thumbv6m-none-eabi thumbv7em-none-eabihf wasm32-unknown-unknown; do
            if [[ $'\n'"$installed_targets"$'\n' == *$'\n'"$target"$'\n'* ]]; then
                run rustup target remove --toolchain stable "$target"
            fi
        done
        installed_components=$(rustup component list --toolchain stable --installed)
        if [[ "$installed_components" == llvm-tools-* || "$installed_components" == *$'\n'llvm-tools-* ]]; then
            run rustup component remove --toolchain stable llvm-tools-preview
        fi
    fi
fi

step 'ESP-IDF: removing SDK, downloaded tools, and caches'
run rm -rf -- "$esp_path" "$idf_tools_path"
run rm -f -- "$HOME/export-esp.sh"

if "$remove_usb_access" && [[ "$platform" == ubuntu ]]; then
    step 'USB: removing matching udev rules and group membership'
    for rule in "$script_dir"/../rules.d/*.rules; do
        destination="/etc/udev/rules.d/${rule##*/}"
        if [[ -f "$destination" ]] && cmp -s "$rule" "$destination"; then
            run sudo rm -f -- "$destination"
        fi
    done
    groups=" $(id -nG) "
    for group in dialout plugdev; do
        if [[ "$groups" == *" $group "* ]]; then
            run sudo gpasswd -d "$(id -un)" "$group"
        fi
    done
    run sudo udevadm control --reload-rules
    run sudo udevadm trigger
fi

if "$remove_system_packages"; then
    step 'System: removing embedded build, flashing, and debug packages'
    packages=()
    if [[ "$platform" == ubuntu ]]; then
        for package in openocd gcc-arm-none-eabi binutils-arm-none-eabi \
            libstdc++-arm-none-eabi-newlib stlink-tools gdb-multiarch cmake ninja-build ccache dfu-util; do
            if status=$(dpkg-query -W -f='${Status}' "$package" 2>/dev/null) && [[ "$status" == 'install ok installed' ]]; then
                packages+=("$package")
            fi
        done
        if (( ${#packages[@]} )); then
            if "$all_yes"; then
                run sudo apt-get remove -y "${packages[@]}"
            else
                run sudo apt-get remove "${packages[@]}"
            fi
        fi
    else
        for package in make openocd gcc-arm-embedded stlink cmake ninja dfu-util ccache; do
            if brew list --versions "$package" >/dev/null 2>&1; then
                packages+=("$package")
            fi
        done
        if (( ${#packages[@]} )); then
            run brew uninstall "${packages[@]}"
        fi
    fi
fi

if "$dry_run"; then
    success 'Dry run complete. No cleanup commands were executed.'
else
    success 'Uninstall complete. Open a fresh terminal before reinstalling.'
    info 'If USB groups were removed, log out and back in to refresh group membership.'
fi
