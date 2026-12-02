# Debugging firmware with GDB

Run the [quick-start installer](../../README.md#quick-start) for your platform
first. It installs:

| Chip | GDB client | Debug server | Connection |
| --- | --- | --- | --- |
| UI: STM32F405 | `gdb-multiarch` on Ubuntu/Debian; `arm-none-eabi-gdb` on macOS | System/Homebrew OpenOCD | ST-Link over SWD |
| NET: ESP32-S3 | `xtensa-esp-elf-gdb` from ESP-IDF | Espressif OpenOCD from ESP-IDF | ESP-Prog over JTAG, or native USB-JTAG if accessible |

GDB reads symbols from an **ELF**, not a `.bin` or `.hex`. Use the ELF from the
exact build flashed on the chip. Commands below run from the Hactar repository
root unless indicated otherwise. Each session uses two terminals: leave OpenOCD
running in one, and use GDB in the other. Stop the first OpenOCD session before
starting another; both examples use TCP port 3333.

The management chip's `debug`/`debug_ui`/`debug_net` modes forward UART logs.
GDB hardware debugging uses a separate SWD/JTAG connection to the target chip.

## UI: ST-Link and SWD

### Connect the probe

Power the board normally and connect an ST-Link to the UI chip's debug signals:

| ST-Link signal | Board signal |
| --- | --- |
| SWDIO | `UI_SWDIO` (STM32 PA13) |
| SWCLK | `UI_SWCLK` (STM32 PA14) |
| GND | GND |
| VTref / target voltage sense | Board 3.3 V reference |
| NRST (recommended) | `UI_NRST` |

Use the connector/test-point locations in the schematic for your board
revision (`hardware/`). Select the UI signals rather than the management
chip's separate SWD signals. VTref is a voltage-sense connection on probes that
provide it; follow your probe's pinout for power connections.

### Build with debug symbols

```bash
cmake -S firmware/ui -B firmware/ui/build -DCMAKE_BUILD_TYPE=Debug
cmake --build firmware/ui/build -j
```

This build enables `-O0 -g` and produces `firmware/ui/build/ui.elf`.

### Start OpenOCD (terminal 1)

Use a fresh terminal **without `idf-get`** so `openocd` resolves to the
system/Homebrew STM32-capable installation and not Espressif's installation.

```bash
env -u OPENOCD_SCRIPTS openocd \
    -f interface/stlink.cfg \
    -f target/stm32f4x.cfg \
    -c "adapter speed 1000"
```

### Start GDB (terminal 2)

```bash
# Ubuntu/Debian
gdb-multiarch firmware/ui/build/ui.elf

# macOS
arm-none-eabi-gdb firmware/ui/build/ui.elf
```

At the GDB prompt:

```gdb
target extended-remote localhost:3333
monitor reset halt
load
monitor reset halt
thbreak main
continue
```

`load` programs the UI flash with the ELF you opened. Once stopped at `main`,
set breakpoints in application code and step through it. To inspect firmware
already on the board, open its matching ELF and omit `load`.

## NET: ESP32-S3 and JTAG

### Connect the probe

For an ESP-Prog, connect its JTAG interface to the following board nets:

| ESP-Prog signal | Board signal | ESP32-S3 pin |
| --- | --- | --- |
| TCK | `NET_MTCK` | GPIO39 |
| TDO | `NET_MTDO` | GPIO40 |
| TDI | `NET_MTDI` | GPIO41 |
| TMS | `NET_MTMS` | GPIO42 |
| GND | GND | GND |

Use 3.3 V signaling and the connector/test points for your board revision.
The ESP32-S3 must route JTAG to these GPIOs: by default it routes JTAG to the
built-in USB controller. Check the device's existing eFuse/strap configuration
against Espressif's [external JTAG setup](https://docs.espressif.com/projects/esp-idf/en/v5.5.3/esp32s3/api-guides/jtag-debugging/configure-other-jtag.html).
The documented `DIS_USB_JTAG` or `STRAP_JTAG_SEL` eFuse changes are irreversible;
connecting an external probe alone does not switch this routing.

Native USB-JTAG is another connection option if the ESP32-S3's own USB D-/D+
(GPIO19/GPIO20) are accessible on your board. Use a direct connection to those
signals; the management chip's USB/UART gateway does not carry USB-JTAG.

### Build and flash a debug image

In a new terminal, activate the SDK installed by quick-start:

```bash
idf-get
xtensa-esp-elf-gdb --version
openocd --version
idf.py -C firmware/net menuconfig
```

In menuconfig, select **Compiler options → Optimization Level → Debug (-Og)**,
then save and exit. Build and flash through the usual management gateway:

```bash
idf.py -C firmware/net build
make flash-net
```

The ELF is `firmware/net/build/net.elf`. Keep the flashed image and this ELF
together when debugging.

### Start Espressif OpenOCD (terminal 1)

```bash
idf-get
openocd -f board/esp32s3-ftdi.cfg
```

For a direct native USB-JTAG connection, use this configuration instead:

```bash
openocd -f board/esp32s3-builtin.cfg
```

`idf-get` adds Espressif's OpenOCD to `PATH` and sets `OPENOCD_SCRIPTS` to its
matching scripts. This is the OpenOCD distribution required for ESP32-S3.

### Start Xtensa GDB (terminal 2)

```bash
idf-get
xtensa-esp-elf-gdb firmware/net/build/net.elf
```

At the GDB prompt:

```gdb
target remote localhost:3333
monitor reset halt
thbreak app_main
continue
```

The ESP image was flashed by `make flash-net`; use that flashing path rather
than the STM32 `load` workflow. `thbreak` uses a temporary hardware breakpoint,
which is useful for code in flash.

## Useful GDB commands

| Command | Action |
| --- | --- |
| `Ctrl-C` | Halt the running target |
| `hbreak function_name` | Set a hardware breakpoint |
| `continue` | Resume execution |
| `next` / `step` | Step over / into a source line |
| `finish` | Run until the current function returns |
| `bt` | Show the current stack trace |
| `info threads` | List threads/tasks exposed by OpenOCD |
| `thread apply all bt` | Show all available thread/task stacks |
| `print variable` | Inspect a variable |
| `info registers` | Inspect CPU registers |
| `delete` | Remove breakpoints |
| `detach` / `quit` | Disconnect / exit GDB |

Halting a chip pauses its part of the inter-chip protocol; communication
timeouts on the other chips are expected while stepping. Hardware breakpoint
slots are limited, so remove unused breakpoints before adding more.

## Debugging Link's Rust firmware

The same probe connections and GDB servers work for Link. Build Rust firmware
from its crate directory using the toolchains described in the main README.
Use the matching Rust ELF in place of the Hactar ELF:

- UI: `link/ui/target/thumbv7em-none-eabihf/debug/ui`
- NET: `link/net/target/xtensa-esp32s3-espidf/debug/net`

For NET, build and flash using Link's SDK selection first, then activate
`idf-get` in the debugger terminals to access the installed GDB/OpenOCD tools.
Set breakpoints on Rust function names from that ELF; `app_main` and the C UI
entry point above are examples for the Hactar firmware.

## Connection troubleshooting

- **USB permission denied on Linux:** log out/in after quick-start adds your
  user to `plugdev`/`dialout`, then reconnect the probe. The installed udev rules
  cover ST-Link, FTDI probes, and Espressif USB-JTAG.
- **UI cannot halt:** check the UI SWD signals, common ground, target power and
  NRST wiring. Try a lower `adapter speed` or connect-under-reset with NRST.
- **NET JTAG scan fails:** verify the chosen adapter configuration and JTAG
  routing (native USB versus external GPIOs), including board straps/eFuses.
- **Wrong OpenOCD scripts or unknown target:** check `command -v openocd` and
  `openocd --version`. Use a fresh shell for UI; use `idf-get` for NET.
- **Optimized-out variables or strange stepping:** rebuild with debug
  optimization and symbols, flash that build, and reopen its ELF in GDB.
