#!/usr/bin/env bash
set -euo pipefail

script_dir=$(CDPATH= cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
# shellcheck source=common.sh
source "$script_dir/common.sh"
platform=ubuntu
parse_options "$@"

[[ $(uname -s) == Linux ]] || die 'This script requires Ubuntu/Debian Linux'
if (( EUID == 0 )); then
    [[ -n "${SUDO_USER:-}" && "$SUDO_USER" != root ]] || die 'Run this script as your normal user (with sudo available)'
    # Only system package and device configuration commands should run as root.
    exec sudo -H -u "$SUDO_USER" bash "$script_dir/ubuntu_quick_start.sh" "$@"
fi
command -v apt-get >/dev/null || die 'apt-get is required (Ubuntu/Debian)'
command -v sudo >/dev/null || die 'sudo is required'
sudo -v

step 'System: installing build, flashing, and UI debug tools'
sudo apt-get update
if "$remove_brltty"; then
    info 'Removing brltty to avoid serial conflicts'
    sudo apt-get remove "${apt_options[@]}" brltty
fi
sudo apt-get install "${apt_options[@]}" \
    build-essential pkg-config openocd libusb-1.0-0-dev libudev-dev libasound2-dev \
    gcc-arm-none-eabi binutils-arm-none-eabi libstdc++-arm-none-eabi-newlib stlink-tools gdb-multiarch \
    git curl ca-certificates wget xz-utils unzip flex bison gperf python3 python3-pip python3-venv \
    cmake ninja-build ccache libffi-dev libssl-dev dfu-util

step 'USB: configuring device access and udev rules'
sudo usermod -aG dialout,plugdev "$(id -un)"
for rule in "$script_dir"/../rules.d/*.rules; do
    # Preserve locally customized rules; install -C/--update=none are not portable.
    destination="/etc/udev/rules.d/${rule##*/}"
    if [[ ! -e "$destination" ]]; then
        sudo install -m 0644 "$rule" "$destination"
    fi
done
sudo udevadm control --reload-rules
sudo udevadm trigger

install_esp_idf
install_link_tools
configure_shell "$HOME/.bashrc"
info 'Log out and back in for dialout/plugdev group membership to take effect.'
