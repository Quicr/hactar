# Flash and Configure Hactar Firmware

You are helping the user flash and configure a Hactar device. Run shell commands with the
Bash tool. If any step fails, **stop and present the user with clearly labelled options**
rather than autonomously retrying or trying alternative approaches — especially for anything
that changes state on the board. Only proceed once the user has chosen an option. Do not ask
the user to run commands themselves unless device interaction (physical USB connection,
bootloader buttons) is genuinely required.

---

## Stage 1 — Detect repo root

```bash
git rev-parse --show-toplevel
```

Set REPO_ROOT to that path.

---

## Stage 2 — Detect the serial port

List all USB serial ports on the platform:

```bash
# macOS — list everything under /dev/cu.* that looks like a serial device
ls /dev/cu.usb* /dev/cu.wch* /dev/cu.SLAB* 2>/dev/null | sort
# Linux
ls /dev/ttyUSB* /dev/ttyACM* 2>/dev/null | sort
```

Present the numbered list to the user and ask them to pick one, e.g.:

> Found the following USB serial ports:
>   1: /dev/cu.usbserial-10
>   2: /dev/cu.usbmodem14201
> Which port is the Hactar device? [1-2]

If exactly one port is found, confirm it with the user before proceeding rather than
silently assuming. If none are found, ask the user to connect the device and re-run.

Store the chosen port as `SERIAL_PORT`.

---

## Stage 3 — Choose flash/configure mode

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

Confirm the device is connected (use port detection above), then ask for WiFi credentials:

```
Please connect the Hactar device via USB, then press Enter.
Do you want to configure WiFi? If yes, provide the SSID and password.
```

If the user provides WiFi credentials:
```bash
cd "$REPO_ROOT"
make full_configure port="$SERIAL_PORT" wifi_ssid='<ssid>' wifi_password='<password>'
```

If no WiFi (configure later):
```bash
cd "$REPO_ROOT"
make full_configure port="$SERIAL_PORT"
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
make flash port="$SERIAL_PORT"
```

Runs `flash-mgmt`, `flash-ui`, `flash-net` in sequence.

### Option C: configure only

Ask for WiFi credentials if needed, then:
```bash
cd "$REPO_ROOT"
make configure port="$SERIAL_PORT"                                          # no WiFi
make configure port="$SERIAL_PORT" wifi_ssid='<ssid>' wifi_password='<password>'   # with WiFi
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

## Stage 4 — Verify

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
