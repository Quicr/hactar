#!/usr/bin/env bash
set -euo pipefail

script_dir=$(CDPATH= cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
# shellcheck source=common.sh
source "$script_dir/common.sh"
platform=macos
parse_options "$@"

[[ $(uname -s) == Darwin ]] || die 'This script requires macOS'
(( EUID != 0 )) || die 'Run this script as your normal user, without sudo'
command -v brew >/dev/null || die 'Install Homebrew first: https://brew.sh/'
xcode-select -p >/dev/null 2>&1 || die 'Install Command Line Tools first: xcode-select --install'

if "$all_yes"; then
    export NONINTERACTIVE=1
fi

step 'System: installing build, flashing, and UI debug tools'
# The gcc-arm-embedded cask includes arm-none-eabi-gdb as well as the compiler.
brew install make openocd libusb pkgconf gcc-arm-embedded stlink \
    git curl python@3.12 cmake ninja dfu-util ccache openssl@3
arm-none-eabi-gdb --version >/dev/null
# Use libclang from the active Xcode/Command Line Tools toolchain for bindgen.
# xcrun handles both standalone Command Line Tools and full Xcode layouts.
native_clang=$(xcrun --find clang)
native_libclang_dir="$(dirname "$native_clang")/../lib"
[[ -f "$native_libclang_dir/libclang.dylib" ]] || \
    die "Apple's selected toolchain is missing $native_libclang_dir/libclang.dylib; check xcode-select -p and your Xcode/Command Line Tools installation"
export LIBCLANG_PATH="$native_libclang_dir"
export COREAUDIO_SDK_PATH="$(xcrun --sdk macosx --show-sdk-path)"
for header in AudioUnit/AudioUnit CoreAudio/CoreAudio; do
    [[ -f "$COREAUDIO_SDK_PATH/System/Library/Frameworks/${header%/*}.framework/Headers/${header##*/}.h" ]] || \
        die "Apple's selected macOS SDK is missing $header.h under $COREAUDIO_SDK_PATH; check xcode-select -p and your Xcode/Command Line Tools installation"
done
# Bindgen otherwise assumes libclang's default target matches the Rust host;
# a cross-compilation environment can violate that assumption. Target-qualified
# variables select the native SDK/architecture without changing ESP32 flags.
export BINDGEN_EXTRA_CLANG_ARGS_aarch64_apple_darwin="--target=arm64-apple-darwin -isysroot \"$COREAUDIO_SDK_PATH\""
export BINDGEN_EXTRA_CLANG_ARGS_x86_64_apple_darwin="--target=x86_64-apple-darwin -isysroot \"$COREAUDIO_SDK_PATH\""
# Use a Python version supported by this ESP-IDF release rather than Homebrew's latest.
python_prefix=$(brew --prefix python@3.12)
export PATH="$python_prefix/libexec/bin:$PATH"

install_esp_idf
install_link_tools
case "${SHELL:-/bin/zsh}" in
    */bash) configure_shell "$HOME/.bash_profile" ;;
esac
# Configure Zsh even when SHELL still names Bash (for example, Zsh started from
# a Bash login shell). Zsh reads startup files from ZDOTDIR when it is set.
zsh_dir="${ZDOTDIR:-$HOME}"
mkdir -p "$zsh_dir"
configure_shell "$zsh_dir/.zshrc"
