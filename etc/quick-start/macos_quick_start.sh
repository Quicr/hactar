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
# Use a Python version supported by this ESP-IDF release rather than Homebrew's latest.
python_prefix=$(brew --prefix python@3.12)
export PATH="$python_prefix/libexec/bin:$PATH"

install_esp_idf
install_link_tools
case "${SHELL:-/bin/zsh}" in
    */bash) configure_shell "$HOME/.bash_profile" ;;
    *) configure_shell "$HOME/.zshrc" ;;
esac
