# UI peripheral reconstruction reference

Audience: agents implementing a bare-metal port, a Rust rewrite, or a hand-rolled
HAL for the STM32F405 UI. Pin directions are relative to the UI MCU. Register
values below are **field values**, not whole-register writes, unless stated.

## 1. Authority and source map

- [peripherals.md](peripherals.md): concise interface reference; timer section
  follows the **proposed** diagram assignment.
- [diagram/index.html](../diagram/index.html): visualization; timer mappings are
  **proposed**, not proof of the current executable configuration.
- Current C/C++ initialization and callbacks define the baseline behavior.
- Use STM32F405 **RM0090**, the device datasheet, and the matching ES8311
  datasheet for register semantics. Do not substitute an F7/H7 timer, DMA, I2C,
  or USART programming model.

| Concern | Primary source / symbols |
| --- | --- |
| RCC and peripheral initialization | [Core/Src/main.c](../Core/Src/main.c): `SystemClock_Config`, `MX_*_Init` |
| Pin names | [Core/Inc/main.h](../Core/Inc/main.h): `*_Pin`, `*_GPIO_Port` |
| AF, DMA, NVIC setup | [Core/Src/stm32f4xx_hal_msp.c](../Core/Src/stm32f4xx_hal_msp.c): `HAL_*_MspInit`, `HAL_TIM_MspPostInit` |
| IRQ routing | [Core/Src/stm32f4xx_it.c](../Core/Src/stm32f4xx_it.c) |
| Device register layouts / IRQ enums | [stm32f405xx.h](../Drivers/CMSIS/Device/ST/STM32F4xx/Include/stm32f405xx.h) |
| HAL field encoding / transfer sequencing | [HAL driver headers](../Drivers/STM32F4xx_HAL_Driver/Inc/), [HAL driver sources](../Drivers/STM32F4xx_HAL_Driver/Src/) |
| Runtime binding / callbacks | [src/app_main.cc](../src/app_main.cc): global driver objects, `AudioCallback`, `HAL_*Callback` |
| Clock constants / tick priority | [Core/Inc/stm32f4xx_hal_conf.h](../Core/Inc/stm32f4xx_hal_conf.h) |
| Reset / FPU setup | [startup_stm32f405xx.s](../startup_stm32f405xx.s), [Core/Src/system_stm32f4xx.c](../Core/Src/system_stm32f4xx.c) |
| Memory placement | [STM32F405XX_FLASH.ld](../STM32F405XX_FLASH.ld) |
| Display commands / transfers | [src/graphics/ili9341.cc](../src/graphics/ili9341.cc), [src/screen.cc](../src/screen.cc) |
| Audio register sequence | [src/audio_chip.cc](../src/audio_chip.cc): `AudioChip::Init`, `InitClockManager`, `InitSerialData` |
| Audio sizes | [firmware/shared/include/constants.hh](../../shared/include/constants.hh) |
| Serial DMA adapter | [src/serial.cc](../src/serial.cc) |
| Wire framing | [serial_handler.cc](../../shared/src/serial_handler.cc), [link_packet_t.hh](../../shared/include/link_packet_t.hh), [ui_mgmt_link.h](../../shared/include/ui_mgmt_link.h), [ui_net_link.hh](../../shared/include/ui_net_link.hh) |
| Persistent configuration | [inc/config_storage.hh](../inc/config_storage.hh), [inc/m24c02_eeprom.hh](../inc/m24c02_eeprom.hh) |
| Keyboard / buttons / LEDs | [src/keyboard.cc](../src/keyboard.cc), [src/button.cc](../src/button.cc), [src/led_control.cc](../src/led_control.cc) |
| Hardware boot nets | [EV19.2 UI schematic](../../../hardware/ev19.2/ui.kicad_sch) |
| ES8311 specification | [hardware/datasheets/es8311-ds.pdf](../../../hardware/datasheets/es8311-ds.pdf) |

Re-read these symbols in the checkout being ported. Do not treat comments, an
earlier conversation, or the proposed graph as a register dump.

## 2. Current firmware versus proposed timer assignment

| Timer | Current C/C++ baseline | Proposed diagram / rewrite target |
| --- | --- | --- |
| TIM2 | PSC 839, ARR 100; polls five button objects | Same |
| TIM3 | PSC 83, ARR 199, OPM=1; audio callback starts it; expiry clears PC2; also configures RGB PWM channels | RGB LED only; OPM=0; retain 5 kHz PWM configuration |
| TIM4 | PSC 8399, ARR 4999; initialized, not started; callback sets `ptt_state` and calls `LedGOff()` | UI_READY only; PSC 83, ARR 199, OPM=1; audio callback starts it; expiry clears PC2 |
| TIM5 | PSC 8399, ARR 4999; AI PTT release tail; callback also calls `LedBOff()` | AI PTT tail only; remove LED side effect |
| TIM6 | PSC 16799, ARR 99; keyboard scan | Same |

The timer reassignment is not implemented by these documentation files. A port
must explicitly choose baseline parity or the proposed mapping. Do not migrate
the old TIM4 PTT callback into the new UI_READY role.

## 3. Startup and memory contract

1. Initialize stack, vector table, `.data`, `.bss`, and required language runtime
   initialization. Existing C++ code uses static constructors.
2. Enable CP10/CP11 access in `SCB_CPACR` for the Cortex-M4F. Match the hard-float
   ABI when linking existing ARM objects/libraries.
3. Baseline `HAL_Init()` selects `NVIC_PRIORITYGROUP_4` and a 1 ms SysTick.
   SysTick priority is 15. Update `SystemCoreClock`/equivalent after changing RCC.
4. Establish clocks and Flash latency before running the application.
5. Baseline initialization order: GPIO → DMA → I2C1 → I2S3 → SPI1 → USART1 →
   USART2 → TIM2 → RNG → CRC → TIM3 → TIM4 → TIM5 → TIM6 → `app_main()`.
6. `app_main()` starts MGMT reception, initializes the display, starts TIM2/TIM6,
   and configures EEPROM/crypto/audio/network handling. Preserve the actual
   sequencing when replacing those calls.

| Region | Origin | Size | Port requirement |
| --- | --- | --- | --- |
| Flash | `0x08000000` | 1 MiB | Vector/reset/linker placement |
| SRAM | `0x20000000` | 128 KiB | DMA-visible buffers |
| CCM | `0x10000000` | 64 KiB | CPU-only storage; **not DMA-accessible** |

DMA buffers need stable addresses and must outlive transfers. Rust must not let
a borrowed TX/RX buffer move or be mutated by the CPU while DMA owns that region.
This F405 has no data-cache maintenance requirement; do not import H7 cache code.
The existing 0x200 heap and 0x400 stack linker reservations are not measured
runtime high-water marks.

## 4. RCC / power / Flash

| Field | Value | Result |
| --- | --- | --- |
| `RCC_CR.HSEON`, `HSEBYP` | 1, 1 | 12 MHz external HSE input, PH0 |
| `RCC_PLLCFGR.PLLSRC` | 1 | HSE |
| `PLLM`, `PLLN`, `PLLP`, `PLLQ` | 6, 168, 0, 7 | /6, ×168, /2, /7 |
| `RCC_CFGR.SW` | `0b10` | PLLCLK; poll `SWS=0b10` |
| `HPRE`, `PPRE1`, `PPRE2` | `0b0000`, `0b101`, `0b100` | /1, /4, /2 |
| `RCC_PLLI2SCFGR.PLLI2SN`, `PLLI2SR` | 50, 2 | 50 MHz I2S peripheral clock |
| `RCC_CFGR.I2SSRC` | 0 | PLLI2S |
| `PWR_CR.VOS` | Scale 1 | Baseline voltage scaling |
| `FLASH_ACR.LATENCY` | 5 | Five wait states |

```text
PLL input       = HSE / M = 12 MHz / 6 = 2 MHz
PLL VCO         = PLL input × N = 2 MHz × 168 = 336 MHz
SYSCLK          = PLL VCO / P = 336 MHz / 2 = 168 MHz
HCLK            = SYSCLK / HPRE divisor = 168 MHz / 1 = 168 MHz
PCLK1           = HCLK / PPRE1 divisor = 168 MHz / 4 = 42 MHz
PCLK2           = HCLK / PPRE2 divisor = 168 MHz / 2 = 84 MHz
APB1 TIMxCLK    = 2 × PCLK1 = 84 MHz
APB2 TIMxCLK    = 2 × PCLK2 = 168 MHz
PLLQ clock      = PLL VCO / Q = 336 MHz / 7 = 48 MHz
PLLI2S clock    = (HSE / M) × PLLI2SN / PLLI2SR = 50 MHz
```

Timer doubling is hardware-fixed on this F405: ×1 if the APB divisor is 1,
otherwise ×2. There is no independent timer multiplier to program.
Enable PWR before voltage scaling; wait for HSE/PLL readiness; set Flash latency
before increasing HCLK. Preserve reserved bits with field-masked writes.

Clock gates: AHB1 GPIOA/B/C/D/H, DMA1/2, CRC; AHB2 RNG; APB1 I2C1, SPI3, USART2,
TIM2–TIM6, PWR; APB2 SPI1, USART1, SYSCFG. Enable each before register access.

## 5. GPIO / alternate-function contract

Common encodings: `MODER` input=00, output=01, AF=10; `PUPDR` none=00,
up=01, down=10; `OTYPER` push-pull=0, open-drain=1; `OSPEEDR` low=00,
medium=01, very-high=11. Program AF numbers in `AFRL`/`AFRH` per pin.
Use `BSRR` for atomic GPIO set/reset operations.

| Role | UI pins | AF / mode | Pull / speed |
| --- | --- | --- | --- |
| SPI1 SCK / MISO / MOSI | PA5 / PA6 / PA7 | AF5, push-pull | None / very-high |
| Display CS / DC / reset | PB3 / PB8 / PB9 | Output, push-pull | None / low |
| Display backlight | PA8 | Output, push-pull | None / low |
| I2C1 SCL / SDA | PB6 / PB7 | AF4, open-drain | None / very-high |
| I2S3 WS / CK / SD | PA15 / PC10 / PB5 | AF6, push-pull | None / low |
| I2S3ext SD | PB4 | AF7, push-pull | None / low |
| USART1 TX / RX | PA9 / PA10 | AF7, push-pull | None / very-high |
| USART2 TX | PA2 | AF7, push-pull | None / very-high |
| USART2 RX | PA3 | AF7, push-pull | Down / very-high |
| RGB CH1 / CH2 / CH3 | PC6 / PC7 / PC8 | AF2 TIM3, push-pull | None / low |
| Keyboard columns 1–5 | PB11 / PB12 / PB13 / PB14 / PC15 | Output, push-pull | None / low |
| Keyboard rows 1–7 | PC4 / PC5 / PC9 / PC12 / PC13 / PC14 / PB15 | Input | Down |
| PTT / AI PTT | PC0 / PC1 | Input, software active high | Up |
| Headset mic/PTT / plug detect | PA4 / PB1 | Input; PA4 software active low | None |
| Volume up / down | PB10 / PD2 | Input, software active high | None |
| MGMT BOOT1 | PB2 | Input | None |
| MGMT UI_STAT | PC11 | Output, push-pull | Down / medium |
| NET UI_READY | PC2 | Output, push-pull | None / low |
| NET NET_READY | PC3 | Input, EXTI rising | None |
| SWDIO / SWCLK | PA13 / PA14 | SWD | Preserve debug access |

Initial output-low set: keyboard columns, PC2, PC11, display CS/DC/reset and
backlight. Display code later drives reset and CS high. BOOT0 is a dedicated
MCU input connected to MGMT, not a configurable UI GPIO. PH1 is NC.
PC3 EXTI input is configured, but the baseline has no EXTI3 NVIC enable/handler.

## 6. SPI1 / ILI9341

| SPI field | Value |
| --- | --- |
| `CR1.MSTR`, `BIDIMODE`, `RXONLY` | 1, 0, 0 |
| `CR1.DFF`, `LSBFIRST` | 0, 0: 8-bit, MSB first |
| `CR1.CPOL`, `CPHA` | 0, 0: mode 0 |
| `CR1.SSM`, `SSI` | 1, 1: software NSS |
| `CR1.BR` | 000: /2, 84 MHz / 2 = 42 MHz |
| `CR1.CRCEN`, `CR2.FRF` | 0, 0 |
| `CRCPR` | 10; CRC disabled |

- Commands: DC low; data: DC high; CS active low; reset active low; backlight
  active high. RGB565 byte order is high byte first.
- Retain the **complete** `ILI9341::Init()` command arrays and delays. Key values:
  pixel format `0x3A=0x55`, frame control `0xB1={0x00,0x18}`, sleep-out `0x11`,
  display-on `0x29`, landscape MADCTL `0x36=0x28`.
- Reset low 5 ms, then high 120 ms; software reset delay 5 ms; sleep-out delay
  120 ms. Preserve power/gamma command order from the driver.
- Region commands use **inclusive** end coordinates: `0x2A` columns, `0x2B`
  pages, then `0x2C` memory write. Screen bounds are half-open; convert once.
- The active screen path uses `SetRenderRegion`/`Select`/`WriteDataDMA`/
  `Deselect`. Do not accidentally substitute the separate `Render()` convenience
  method with its different `spi_busy`/CS lifecycle.
- TX DMA HT callback prepares the next scanline buffer; TC callback submits it.
  Preserve buffer ownership and do not advance on a rejected DMA submission.
- With hand-rolled SPI, finish the final shift (`BSY=0`) before releasing CS;
  service RXNE/OVR appropriately for a transmit-only use of full-duplex SPI.

## 7. I2C1 / EEPROM / codec control

| I2C field | Value at PCLK1 = 42 MHz |
| --- | --- |
| `CR2.FREQ` | 42 |
| `CCR.FS`, `DUTY`, `CCR` | 0, 0, 210 (`0xD2`) |
| `TRISE` | 43 (`0x2B`) |
| `CR1.ENGC`, `NOSTRETCH` | 0, 0 |
| `OAR1.ADDMODE`, address | 0, 0; preserve required bit 14 as HAL does |
| `OAR2.ENDUAL`, address | 0, 0 |

`SCL = PCLK1 / (2 × CCR) = 42 MHz / 420 = 100 kHz`. No I2C DMA.
HAL expects shifted addresses: codec `0x18 << 1`, EEPROM `0x50 << 1`.
A Rust API accepting 7-bit addresses must receive **0x18 / 0x50**, not 0x30/0xA0.

- Codec write: register byte + value byte. Register verification reads back via
  a register-pointer transmit followed by a receive.
- EEPROM address pointer is one byte; capacity 256 bytes. Version at offset 0
  is big-endian u32. SFrame key at offset 16 is 16 bytes.
- Current EEPROM driver sets page size 16 and write delay 10 ms. Its
  `PerformWrite()` uses `min(1, page_count)` and transmits a fixed 17-byte page
  buffer even for shorter writes. These are existing implementation behaviors,
  **not requirements** for the replacement driver. Verify physical page geometry
  before writing configuration; retain the stored layout.
- F405 I2C uses SR1/SR2/DR/CCR/TRISE, not newer TIMINGR/ISR/ICR registers.
  Preserve ADDR clearing and last-byte ACK/STOP ordering, especially for reads
  of 1 or 2 bytes; inspect the bundled HAL read/write paths when translating.

## 8. I2S3 / I2S3ext / ES8311

| Field | SPI3 | I2S3ext |
| --- | --- | --- |
| `I2SCFGR.I2SMOD` | 1 | 1 |
| `I2SCFG` | 00: slave TX | 01: slave RX |
| `I2SSTD` | 01: left/MSB justified | Same |
| `DATLEN`, `CHLEN` | 00, 1: 16-bit words, 32-bit slots | Same |
| `CKPOL` | 0 | Same |
| `I2SPR.MCKOE` | 0 | No MCLK output |

The codec supplies CK/WS. `I2S_AUDIOFREQ_8K` and the 50 MHz PLLI2S clock do not
generate the incoming sample clock in this mode. Keep each DMA transfer as one
**16-bit word per slot**, not two words just because the wire slot is 32 bits.
The main SPI3 TX and extension RX share clock/frame timing.

### Baseline codec sequence, 8 kHz selection

Numbers are hexadecimal register/value pairs. Preserve ordering and readbacks.

```text
Reset:             00=3F; delay 20 ms
Partial reset:     00=20
Clock manager:     02=98, 03=10, 04=10, 05=00,
                   06=54, 07=05, 08=DB, 01=3F
Serial ports:      09=11, 0A=11
System power:      0D=05, 0D=06, 0E=0A, 0F=00
ADC/DAC:           13=10, 14=10, 16=04, 17=E0,
                   12=01, 31=00, 32=AF, 37=08
GPIO path:         44=00; delay 20 ms
Complete reset:    00=C0; delay 20 ms
```

`WriteRegistersVerify()` adds 1 ms after each successful verified write.
Initial ADC/DAC volume values above come from the constructor; later volume
commands change them.

Compatibility issues to track explicitly, rather than silently correcting:

- Serial register word-length field `(value >> 2) & 7`: 0=24, 1=20, 2=18,
  3=16, 4=32 bits. Current `0x11` selects **32-bit codec words**, unlike the
  STM32's 16-bit word setting. `0x1C` would select undocumented field value 7.
- With 12 MHz codec MCLK, `0x02=0x98` gives internal 19.2 MHz; LRCLK divider
  0x05DB gives 8 kHz; BCLK divider 0x14 gives running 545.455 kHz, with stop
  control enabled. Two 32-bit slots at 8 kHz require 512 kHz if continuous.
- ES8311 datasheet and local register notes disagree on format-bit naming.
  Verify bit alignment against captured serial data before declaring parity.
- Mono is reported duplicated on both I2S slots. Selecting one slot avoids a
  +6 dB amplitude increase from summing identical samples.

Audio DMA baseline: TX and RX each 640 halfwords; HT boundary at 320 halfwords;
two slots × 8 kHz gives a nominal 20 ms processing interval. `ISRCallback()`
alternates the half-buffer pointers and clears the selected playback half.
Implement exactly one application callback per completed half; do not process
the same frame once for RX and again for TX.

## 9. USART / packet compatibility

| Field | MGMT USART1 | NET USART2 |
| --- | --- | --- |
| Bus / PCLK | APB2 / 84 MHz | APB1 / 42 MHz |
| Baud | 1,000,000 | 460,800 |
| Format | 8E1 | 8N1 |
| `CR1.M`, `PCE`, `PS` | 1, 1, 0 | 0, 0, 0 |
| `CR1.OVER8`, `TE`, `RE` | 0, 1, 1 | 0, 1, 1 |
| `CR2.STOP` | 00 | 00 |
| `CR3.RTSE`, `CTSE` | 0, 0 | 0, 0 |
| Calculated `BRR` | `0x0054` | `0x005B` |

BRR values follow the bundled HAL's sampling-16 rounding. Effective baud is
`PCLK / BRR`: exactly 1 Mbaud on USART1 and about 461,538 baud on USART2.
No change to NET parity is implied by the abbreviated diagram labels.

- UART RX uses circular DMA plus IDLE/HT/TC notifications. HAL callback `size`
  is a position in the receive buffer, not necessarily a count of new bytes.
  Preserve wrap handling and avoid counting the same position twice.
- UART TX uses normal DMA. End-of-DMA and UART TC are distinct events; preserve
  the completion semantics expected by `Serial::TxISR()` and the TX queue.
- Clear IDLE/error flags using the F405 SR/DR sequence; a newer USART ICR recipe
  is not equivalent.
- Baseline storage: MGMT RX/TX 1024 bytes each, NET RX/TX 2048 bytes each;
  receive packet slots 1 / 7 respectively. These are implementation capacities,
  not wire-format fields.
- Packet layout: `4C 49 4E 4B` sync, u16 type, u32 length, then `length` payload
  bytes. Type/length are little-endian in this packed STM32 implementation.
  Serialize explicitly in Rust; do not rely on native struct padding.
- Current serial path calls `TLVRead`/`TLVWrite`; the `use_slip` constructor
  argument is unused. Do not introduce SLIP framing during a parity port.
- Keep message IDs and payload formats from the shared protocol headers. Logs
  and battery/USB reports use the MGMT path; any transport redesign is separate.

## 10. DMA / interrupt reconstruction

| Use | Controller / stream / channel | Direction | Mode | PSIZE/MSIZE | PL | NVIC priority |
| --- | --- | --- | --- | --- | --- | --- |
| I2S TX | DMA1 / 7 / 0 | Memory → peripheral | Circular | 01 / 01 | 10 high | 0 |
| I2S extension RX | DMA1 / 0 / 3 | Peripheral → memory | Circular | 01 / 01 | 10 high | 0 |
| SPI1 TX | DMA2 / 3 / 3 | Memory → peripheral | Normal | 00 / 00 | 00 low | 2 |
| SPI1 RX | DMA2 / 0 / 3 | Peripheral → memory | Normal | 00 / 00 | 00 low | 0 |
| USART1 TX | DMA2 / 7 / 4 | Memory → peripheral | Normal | 00 / 00 | 00 low | 1 |
| USART1 RX | DMA2 / 5 / 4 | Peripheral → memory | Circular | 00 / 00 | 00 low | 1 |
| USART2 TX | DMA1 / 6 / 4 | Memory → peripheral | Normal | 00 / 00 | 11 very high | 1 |
| USART2 RX | DMA1 / 5 / 4 | Peripheral → memory | Circular | 00 / 00 | 11 very high | 1 |

- `SxCR.MINC=1`, `PINC=0`; `SxFCR.DMDIS=0`: direct mode, FIFO disabled.
- `SxCR.CIRC=1` for circular rows. This is software half-buffer ping-pong,
  not DMA `DBM` hardware double-buffer mode.
- `PAR` points to the corresponding SPI/I2S/USART `DR`; `M0AR` to stable SRAM;
  `NDTR` counts transfer units, not always bytes. I2S units are halfwords.
- Before reprogramming a stream: clear EN, wait for EN=0, clear its pending
  LIFCR/HIFCR flags, program registers, enable appropriate error/HT/TC events,
  and enable the peripheral DMA request/stream in the required order.
- SPI1, SPI3, USART1/2, TIM2–TIM6 peripheral IRQ priority=0; subpriority=0.
  Raw Cortex-M NVIC priority bytes must use the implemented priority-bit shift;
  HAL priority arguments are not pre-shifted register bytes.
- Timer vectors: `TIM2_IRQHandler`, `TIM3_IRQHandler`, `TIM4_IRQHandler`,
  `TIM5_IRQHandler`, **`TIM6_DAC_IRQHandler`**. DMA vectors name controller and
  stream, not channel. Preserve the startup vector-table association.
- Baseline audio ISR wakes the CPU, swaps audio halves, pulses UI_READY, and
  raises `Audio_Interrupt`. Main-loop logic performs application processing.
- Baseline low power is **Sleep/WFE**, not Stop; SysTick is suspended/resumed.
  Do not switch to a clock-stopping mode without revisiting external I2S/DMA.

## 11. Timer / keyboard / LED behavior

For each timer: counter is up; `ARPE=0`; master trigger `MMS=0`; `MSM=0` where
implemented. TIM2–TIM5 set `CKD=00` (DIV1). TIM6 is a basic timer; do not invent
direction/PWM/CKD fields that it does not implement.

```text
Counter frequency = TIMxCLK / (PSC + 1)
Update interval   = (PSC + 1) × (ARR + 1) / TIMxCLK
```

- Load PSC/ARR before start. Issue `EGR.UG` to latch prescaler changes, then clear
  `SR.UIF` before enabling `DIER.UIE`/NVIC to avoid a spurious initial callback.
- For the proposed TIM4 pulse: PSC=83, ARR=199, OPM=1; establish CNT/UIF state
  before arming; UI_READY high at audio event and low at expiry. PC2 remains a
  **GPIO**, not a TIM4 alternate-function output.
- Proposed TIM3 RGB: `CCMR1.OC1M/OC2M=110`, `CCMR2.OC3M=110` (PWM1),
  active-high `CCER.CCxP=0`, CCR1/2/3=0, OPM=0. Enabling the PWM channels is a
  separate runtime decision; the baseline never calls `HAL_TIM_PWM_Start()`.
- Baseline LED helpers write active-low GPIO while PC6/7/8 are configured AF2.
  Choose PWM or GPIO ownership explicitly; porting the writes alone does not
  make an alternate-function pin a GPIO output.
- Matrix scan: raise one column, read seven rows, lower it; repeat five columns
  per TIM6 callback. Preserve key index mapping from `inc/keyboard.hh`.
- Keyboard debounce/repeat: 200/300 ms. Discrete button polling: 1.01 ms;
  PTT/AI/headset debounce=0, volume debounce/repeat=20/100 ms. All use millisecond
  tick values, not timer callback counts.
- Avoid waiting on a lower-priority SysTick from a high-priority ISR. Translate
  synchronization and buffer ownership deliberately rather than copying every
  `__disable_irq()` / `__enable_irq()` into a new HAL unchanged.

## 12. Internal peripheral dependencies

- CRC: AHB1 clock; `protector.cc::cmox_ll_init()` releases CRC reset/enables
  its clock. Retain this dependency if retaining the CMOX binary integration.
- RNG: AHB2 clock, 48 MHz domain, `RNG_CR.RNGEN=1` through HAL initialization.
  For a replacement API, wait for DRDY and handle clock/seed error flags.
- Battery/USB UI status arrives through MGMT messages, not a UI ADC channel.

## 13. Port acceptance and cross-reference checks

| Area | Compare / exercise |
| --- | --- |
| Clock tree | RCC source/readiness/prescalers; HCLK 168, PCLK1 42, PCLK2 84 MHz |
| GPIO | Role, AF, pull, initial level; preserve SWD pins and boot inputs |
| UART | BRR, parity/word length, IDLE/DMA wrapping, full packet captures both ways |
| I2C | Addresses, one/two/multiple-byte reads, codec readback, EEPROM write/read across page boundaries |
| Audio | CK/WS edge alignment, slot word width, one callback/half, no RX/TX duplication |
| Display | Init command trace, inclusive region endpoints, RGB565 byte order, partial last scanline chunk, rejected transfer retry |
| Timers | PSC/ARR latch, period, first expiry, restart behavior, proposed TIM4 pulse routing |
| Protocol | Golden byte sequences for sync/type/length/payload and control IDs |
| Memory | All DMA buffers in accessible SRAM with stable lifetime |

For a documentation-only change, validate links and values; do not claim hardware
tests. For a rewrite, use native tests for protocol encoders, framebuffer/scanline
generation, ring indices, and timer/baud calculations, plus on-target register and
signal captures. Check the current checkout's test targets before documenting
commands: not every branch contains the doctest runner or DisplayDriver refactor.

Keep [peripherals.md](peripherals.md), this reference, and the diagram's device,
timer, and link data aligned after implementation. Remove a proposed/current
distinction only after the code and callbacks actually match.
