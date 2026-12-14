## Connection overview

Sources: [UI pin definitions](https://github.com/quicr/hactar/blob/main/firmware/ui/Core/Inc/main.h#L72),
[GPIO and peripheral initialization](https://github.com/quicr/hactar/blob/main/firmware/ui/Core/Src/main.c#L127),
[alternate-function setup](https://github.com/quicr/hactar/blob/main/firmware/ui/Core/Src/stm32f4xx_hal_msp.c#L153), and the
[EV19.2 UI schematic](https://github.com/quicr/hactar/blob/main/hardware/ev19.2/ui.kicad_sch#L1).
Timer assignments marked **proposed** follow the
[reconstruction reference](https://github.com/quicr/hactar/blob/main/firmware/ui/docs/ui-peripherals-agents.md#L43).

```text
                    STM32F405 UI
 ILI9341 display    <--------- SPI1 + CS/DC/reset/backlight GPIO
 ES8311 codec       <--------> I2C1 (control)
 ES8311 codec       <--------> I2S3 + I2S3ext (playback/capture)
 M24C02 EEPROM      <--------> I2C1 (shared with codec)
 MGMT MCU           ---------- USART1 + UI_STAT/BOOT0/BOOT1
 NET MCU            <--------> USART2 + UI_READY/NET_READY GPIO
 Keyboard matrix    <--------> 5 column outputs + 7 row inputs
 PTT/volume/headset ---------> GPIO inputs
 RGB LED            <--------- TIM3 CH1/CH2/CH3, PC6/PC7/PC8
 UI_READY           <--------- TIM4 callback, PC2 GPIO
 External clock     ---------> PH0 / HSE input, 12 MHz
 SWD debugger       <--------> PA13/PA14 + reset
```

## 1. MCU clock tree

Sources: [`SystemClock_Config()`](https://github.com/quicr/hactar/blob/main/firmware/ui/Core/Src/main.c#L161),
[`HSE_VALUE` and HAL clock configuration](https://github.com/quicr/hactar/blob/main/firmware/ui/Core/Inc/stm32f4xx_hal_conf.h#L98),
[`HAL_RCC_GetClockConfig()` / clock calculations](https://github.com/quicr/hactar/blob/main/firmware/ui/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_rcc.c#L1058),
and [RCC register definitions](https://github.com/quicr/hactar/blob/main/firmware/ui/Drivers/CMSIS/Device/ST/STM32F4xx/Include/stm32f405xx.h#L9137).

| Register field / setting | Configured value | Field encoding |
| --- | --- | --- |
| HSE mode (`RCC_CR.HSEBYP`) | Bypass | `1` |
| PLL source mux (`RCC_PLLCFGR.PLLSRC`) | HSE | `1` |
| /M (`RCC_PLLCFGR.PLLM`) | 6 | `6` |
| ×N (`RCC_PLLCFGR.PLLN`) | 168 | `168` |
| /P (`RCC_PLLCFGR.PLLP`) | 2 | `0` |
| /Q (`RCC_PLLCFGR.PLLQ`) | 7 | `7` |
| System clock mux (`RCC_CFGR.SW`) | PLLCLK | `0b10` |
| AHB prescaler (`RCC_CFGR.HPRE`) | 1 | `0b0000` |
| APB1 prescaler (`RCC_CFGR.PPRE1`) | 4 | `0b101` |
| APB2 prescaler (`RCC_CFGR.PPRE2`) | 2 | `0b100` |
| PLLI2S ×N (`RCC_PLLI2SCFGR.PLLI2SN`) | 50 | `50` |
| PLLI2S /R (`RCC_PLLI2SCFGR.PLLI2SR`) | 2 | `2` |

| Clock / label | Equation | Values / result |
| --- | --- | --- |
| HSE input | External clock | **12 MHz**, bypass mode, PH0 (`MCLK` label) |
| PLL input | `HSE / PLLM` | `12 MHz / 6` = **2 MHz** |
| Main PLL VCO | `(HSE / PLLM) × PLLN` | `(12 MHz / 6) × 168` = **336 MHz** |
| System clock (`SYSCLK`) | `PLL VCO / PLLP` | `336 MHz / 2` = **168 MHz** |
| AHB / CPU clock (`HCLK`) | `SYSCLK / AHB prescaler` | `168 MHz / 1` = **168 MHz** |
| APB1 peripheral clock (`PCLK1`) | `HCLK / APB1 prescaler` | `168 MHz / 4` = **42 MHz** |
| APB1 timer clock (`TIMxCLK`, APB1) | `PCLK1 × timer multiplier` | `42 MHz × 2` = **84 MHz** |
| APB2 peripheral clock (`PCLK2`) | `HCLK / APB2 prescaler` | `168 MHz / 2` = **84 MHz** |
| APB2 timer clock (`TIMxCLK`, APB2) | `PCLK2 × timer multiplier` | `84 MHz × 2` = **168 MHz** |
| PLLQ / RNG clock | `PLL VCO / PLLQ` | `336 MHz / 7` = **48 MHz** |
| PLLI2S output | `(HSE / PLLM) × PLLI2SN / PLLI2SR` | `(12 MHz / 6) × 50 / 2` = **50 MHz** |
| HAL tick | Default SysTick period | **1 ms** |

```text
APB1: prescaler = 4 → TIMxCLK = 2 × (168 MHz / 4) = 84 MHz
APB2: prescaler = 2 → TIMxCLK = 2 × (168 MHz / 2) = 168 MHz
```

- AHB / APB1 / APB2 prescaler fields: **RCC_CFGR.HPRE / PPRE1 / PPRE2**.
- Timer multiplier: **×1 for APB prescaler = 1; ×2 otherwise**, hardware fixed.
- APB1 timers: **TIM2–TIM7, TIM12–TIM14**.
- APB2 timers: **TIM1, TIM8–TIM11**.

## 2. Display: ILI9341 on SPI1

Sources: [`MX_SPI1_Init()`](https://github.com/quicr/hactar/blob/main/firmware/ui/Core/Src/main.c#L327),
[`MX_DMA_Init()`](https://github.com/quicr/hactar/blob/main/firmware/ui/Core/Src/main.c#L673),
[`HAL_SPI_MspInit()`](https://github.com/quicr/hactar/blob/main/firmware/ui/Core/Src/stm32f4xx_hal_msp.c#L421),
[ILI9341 driver](https://github.com/quicr/hactar/blob/main/firmware/ui/src/graphics/ili9341.cc#L38), and
[screen transfers](https://github.com/quicr/hactar/blob/main/firmware/ui/src/screen.cc#L203).

| Role | Pin / configuration |
| --- | --- |
| SCK | PA5 - AF5 |
| MOSI | PA7 - AF5 |
| MISO | PA6 - AF5 |
| CS | PB3 - GPIO, active low |
| DC | PB8 - GPIO |
| Reset | PB9 - GPIO, active low |
| Backlight | PA8 - GPIO, active high |

- Peripheral: **SPI1** on APB2.
- Mode: **master** (`SPI_MODE_MASTER`).
- Direction: **two-line full duplex** (`SPI_DIRECTION_2LINES`).
- Data size: **8 bit** (`SPI_DATASIZE_8BIT`).
- Clock polarity: **idle low**, CPOL = 0 (`SPI_POLARITY_LOW`).
- Clock phase: **first edge**, CPHA = 0 (`SPI_PHASE_1EDGE`).
- Slave-select management: **software NSS** (`SPI_NSS_SOFT`).
- Baud-rate prescaler: **divide by 2** (`SPI_BAUDRATEPRESCALER_2`).
- Clock speed: `SCK = PCLK2 / SPI prescaler = 84 MHz / 2 = 42 MHz`.
- Bit order: **MSB first** (`SPI_FIRSTBIT_MSB`).
- TI frame format: **disabled** (`SPI_TIMODE_DISABLE`).
- Hardware SPI CRC calculation: **disabled** (`SPI_CRCCALCULATION_DISABLE`).
- CRC polynomial setting: **10** (`CRCPolynomial = 10`).
- SPI GPIO configuration: **AF5, push-pull, no internal pull-up/down, very-high
  GPIO speed** for PA5/PA6/PA7.
- DMA configuration: **normal mode, byte alignment, memory increment enabled,
  peripheral increment disabled, FIFO disabled, low DMA priority** for both
  configured SPI1 DMA streams.
- TX DMA: **DMA2 stream 3, channel 3**.
- RX DMA: **DMA2 stream 0, channel 3**; unused by the display driver.
- Interrupt configuration: SPI1 IRQ priority **0**, TX DMA IRQ priority **2**,
  RX DMA IRQ priority **0**; all subpriorities are zero.

## 3. I2C1 bus: ES8311 control & EEPROM

Sources: [`MX_I2C1_Init()`](https://github.com/quicr/hactar/blob/main/firmware/ui/Core/Src/main.c#L233),
[`HAL_I2C_MspInit()`](https://github.com/quicr/hactar/blob/main/firmware/ui/Core/Src/stm32f4xx_hal_msp.c#L153),
[codec control driver](https://github.com/quicr/hactar/blob/main/firmware/ui/src/audio_chip.cc#L25),
[EEPROM driver](https://github.com/quicr/hactar/blob/main/firmware/ui/inc/m24c02_eeprom.hh#L9), and
[persistent configuration layout](https://github.com/quicr/hactar/blob/main/firmware/ui/inc/config_storage.hh#L14).

| Signal | UI pin | Configuration |
| --- | --- | --- |
| SCL | PB6 (`UI_SCL1`) | AF4, open drain, no internal pull-up |
| SDA | PB7 (`UI_SDA1`) | AF4, open drain, no internal pull-up |

- Peripheral: **I2C1** on APB1, **42 MHz PCLK1**.
- Operating mode: **master**.
- Bus speed: **100 kHz**, standard mode.
- Duty cycle: **2** (`I2C_DUTYCYCLE_2`).
- Addressing: **7-bit** (`I2C_ADDRESSINGMODE_7BIT`).
- Own address 1 / 2: **`0x00` / `0x00`**.
- Dual addressing: **disabled**.
- General call: **disabled**.
- Clock stretching: **enabled** (`I2C_NOSTRETCH_DISABLE`).
- GPIO: **AF4, open drain, no internal pull-up/down, very-high GPIO speed**.
- Transfers: **blocking HAL transmit/receive**.
- DMA: **not configured**.

### I2C device addresses

Both devices share **I2C1**. The firmware passes the **7-bit device address shifted
left by one bit** to HAL; HAL sets the read/write bit for each transfer.

| Device | 7-bit address | Address passed to HAL | Wire address byte (write / read) | Source |
| --- | --- | --- | --- | --- |
| ES8311 codec | `0x18` | `0x30` (`0x18 << 1`) | `0x30` / `0x31` | [`Es8311_I2c_Address`](https://github.com/quicr/hactar/blob/main/firmware/ui/inc/audio_chip.hh#L78) |
| M24C02 EEPROM | `0x50` | `0xA0` (`0x50 << 1`) | `0xA0` / `0xA1` | [`Device_Addr`](https://github.com/quicr/hactar/blob/main/firmware/ui/inc/m24c02_eeprom.hh#L180) |

The configured own addresses (`0x00` / `0x00`) above are STM32 peripheral settings,
not the addresses used to access these devices.

- EEPROM capacity: **256 bytes**.
- EEPROM driver page size: **16 bytes**.
- EEPROM driver write delay: **10 ms**.
- Version offset: **0**; SFrame key offset: **16**, key length: **16 bytes**.

## 4. Audio: ES8311 on I2S3 / I2S3ext

Sources: [`MX_I2S3_Init()`](https://github.com/quicr/hactar/blob/main/firmware/ui/Core/Src/main.c#L267),
[`HAL_I2S_MspInit()`](https://github.com/quicr/hactar/blob/main/firmware/ui/Core/Src/stm32f4xx_hal_msp.c#L221),
[`AudioChip::InitClockManager()`](https://github.com/quicr/hactar/blob/main/firmware/ui/src/audio_chip.cc#L241),
[`AudioChip::InitSerialData()`](https://github.com/quicr/hactar/blob/main/firmware/ui/src/audio_chip.cc#L282),
[audio constants](https://github.com/quicr/hactar/blob/main/firmware/shared/include/constants.hh#L6), and the
[ES8311 datasheet](https://github.com/quicr/hactar/blob/main/hardware/datasheets/es8311-ds.pdf).

| Signal | UI pin | Direction | Interface |
| --- | --- | --- | --- |
| LRCLK / WS | PA15 (`I2S_DACLRC`) | Input | I2S3_WS, AF6 |
| BCLK | PC10 (`I2S_BCLK`) | Input | I2S3_CK, AF6 |
| DAC data | PB5 (`I2S_DACDAT`) | Output | I2S3_SD, AF6; UI playback to codec |
| ADC data | PB4 (`I2S_ADCDAT`) | Input | I2S3ext_SD, AF7; codec capture to UI |

### STM32 settings

- Peripheral: **SPI3 / I2S3 + I2S3ext**, APB1.
- Mode: **slave TX**, full-duplex RX **enabled**.
- Framing: **MSB-justified** (`I2S_STANDARD_MSB`) (Left-justified).
- Clock polarity: **low** (`I2S_CPOL_LOW`).
- Data format: **16-bit data, 32-bit slots, two slots/frame** (`I2S_DATAFORMAT_16B_EXTENDED`).
- Configured sample rate: **8 kHz** (`I2S_AUDIOFREQ_8K`).
- Clock source setting: **PLLI2S, 50 MHz** (`I2S_CLOCK_PLL`).
- STM32 MCLK output: **disabled**.
- GPIO: **alternate-function push-pull, no pull, low GPIO speed**.
- TX/RX DMA: **circular, 16-bit alignment, high DMA priority**.

- Audio interval: **20 ms**.

### ES8311 register settings

| Register | Value | Meaning relevant to clocking |
| --- | --- | --- |
| `0x00` | `0xC0` | Master mode |
| `0x01` | `0x3F` | Clock source selected from MCLK pin |
| `0x02` | `0x98` | Internal predivide by 5, multiply by 8; 19.2 MHz if MCLK is 12 MHz |
| `0x03`, `0x04` | `0x10`, `0x10` | ADC/DAC oversampling fields |
| `0x05` | `0x00` | ADC/DAC clock divider fields zero |
| `0x06` | `0x54` | BCLK divider encoding `0x14` = /22; bit 6 enables stop-after-transfer behavior |
| `0x07:0x08` | `0x05DB` | LRCLK divider = 1499, giving /1500 |
| `0x09`, `0x0A` | `0x11`, `0x11` | 32-bit codec word-length fields, serial format field = 1 |

- MCLK: **12 MHz**.
- Calculated internal clock: `12 MHz / 5 × 8` = **19.2 MHz**.
- Calculated LRCLK: `12 MHz / (1499 + 1)` = **8 kHz**.
- Calculated running BCLK: `12 MHz / 22` = **545.455 kHz**; stop control **enabled**.
- STM32 slot-rate requirement: `8 kHz × 2 × 32` = **512 kHz**.
- Word-width settings: STM32 **16-bit on 32 bit frames**, ES8311 **32-bit**.

## 5. Management MCU

Sources: [`MX_USART1_UART_Init()`](https://github.com/quicr/hactar/blob/main/firmware/ui/Core/Src/main.c#L609),
[`MX_GPIO_Init()`](https://github.com/quicr/hactar/blob/main/firmware/ui/Core/Src/main.c#L713),
[`HAL_UART_MspInit()`](https://github.com/quicr/hactar/blob/main/firmware/ui/Core/Src/stm32f4xx_hal_msp.c#L725),
[MGMT serial binding](https://github.com/quicr/hactar/blob/main/firmware/ui/src/app_main.cc#L90),
[serial DMA adapter](https://github.com/quicr/hactar/blob/main/firmware/ui/src/serial.cc#L24), and
[UI–MGMT protocol](https://github.com/quicr/hactar/blob/main/firmware/shared/include/ui_mgmt_link.h#L5).

- Peripheral: **USART1**, APB2.
- Baud: **1,000,000**.
- Format: **8E1**.
- Mode: **TX + RX**.
- Oversampling: **16×**.
- Flow control: **none**.
- TX DMA: **DMA2 stream 7, channel 4**, normal, byte.
- RX DMA: **DMA2 stream 5, channel 4**, circular, receive-to-idle, byte.
- Traffic: **control, logs**.

| Role | Pin / configuration |
| --- | --- |
| TX | PA9 - AF7, no pull |
| RX | PA10 - AF7, no pull |
| UI_STAT | PC11 - output push-pull, pull-down, initially low |
| BOOT0 | Dedicated BOOT0 pin - input from MGMT |
| BOOT1 | PB2 - input from MGMT, no pull |

## 6. Network MCU

Sources: [`MX_USART2_UART_Init()`](https://github.com/quicr/hactar/blob/main/firmware/ui/Core/Src/main.c#L642),
[`MX_GPIO_Init()`](https://github.com/quicr/hactar/blob/main/firmware/ui/Core/Src/main.c#L713),
[`HAL_UART_MspInit()`](https://github.com/quicr/hactar/blob/main/firmware/ui/Core/Src/stm32f4xx_hal_msp.c#L725),
[NET serial binding](https://github.com/quicr/hactar/blob/main/firmware/ui/src/app_main.cc#L83),
[`AudioCallback()`](https://github.com/quicr/hactar/blob/main/firmware/ui/src/app_main.cc#L326),
[IRQ handlers](https://github.com/quicr/hactar/blob/main/firmware/ui/Core/Src/stm32f4xx_it.c#L233), and
[UI–NET protocol](https://github.com/quicr/hactar/blob/main/firmware/shared/include/ui_net_link.hh#L12).
The proposed UI_READY timer mapping is described in
[the reconstruction reference](https://github.com/quicr/hactar/blob/main/firmware/ui/docs/ui-peripherals-agents.md#L43).

- Peripheral: **USART2**, APB1.
- Baud: **460,800**.
- Format: **8N1**.
- Mode: **TX + RX**.
- Oversampling: **16×**.
- Flow control: **none**.
- TX DMA: **DMA1 stream 6, channel 4**, normal, byte.
- RX DMA: **DMA1 stream 5, channel 4**, circular, receive-to-idle, byte.

| Role | Pin / configuration |
| --- | --- |
| TX | PA2 - AF7, no pull |
| RX | PA3 - AF7, pull-down |
| UI_READY | PC2 - output push-pull, no pull, initially low; TIM4 callback, 200 µs |
| NET_READY | PC3 - rising-edge EXTI input, no pull; EXTI3 NVIC/handler not configured |

## 7. Keyboard, buttons, and headset

Sources: [pin definitions](https://github.com/quicr/hactar/blob/main/firmware/ui/Core/Inc/main.h#L72),
[`MX_GPIO_Init()`](https://github.com/quicr/hactar/blob/main/firmware/ui/Core/Src/main.c#L713),
[`MX_TIM2_Init()`](https://github.com/quicr/hactar/blob/main/firmware/ui/Core/Src/main.c#L365),
[`MX_TIM6_Init()`](https://github.com/quicr/hactar/blob/main/firmware/ui/Core/Src/main.c#L571),
[keyboard and button instances](https://github.com/quicr/hactar/blob/main/firmware/ui/src/app_main.cc#L140),
[polling callbacks](https://github.com/quicr/hactar/blob/main/firmware/ui/src/app_main.cc#L602),
[keyboard scanning](https://github.com/quicr/hactar/blob/main/firmware/ui/src/keyboard.cc#L24), and
[button debounce / repeat logic](https://github.com/quicr/hactar/blob/main/firmware/ui/src/button.cc#L28).

### Keyboard matrix

- Interface: **GPIO matrix**, Q10 keyboard, **5 columns × 7 rows**.

| Signal group | Pins, in index order | Configuration |
| --- | --- | --- |
| Columns 1–5 | PB11, PB12, PB13, PB14, PC15 | Push-pull outputs, no pull; initially low |
| Rows 1–7 | PC4, PC5, PC9, PC12, PC13, PC14, PB15 | Inputs, internal pull-downs |

- Scan timer: **TIM6, 20 ms / 50 Hz**.
- Debounce: **200 ms**.
- Repeat interval: **300 ms**.

### PTT buttons

| Signal | Pin | Firmware configuration / use |
| --- | --- | --- |
| PTT button | PC0 | Input, pull-up; `Button` configured active high, zero debounce |
| AI PTT button | PC1 | Input, pull-up; `Button` configured active high, zero debounce |

### Volume buttons

| Role | Pin | Configuration |
| --- | --- | --- |
| Volume up | PB10 | Input, no pull; active high, 20 ms debounce, 100 ms repeat |
| Volume down | PD2 | Input, no pull; active high, 20 ms debounce, 100 ms repeat |

### Headset

| Role | Pin | Configuration |
| --- | --- | --- |
| Mic/PTT IO | PA4 | Digital input, no pull; active low, zero debounce |
| Plug detect | PB1 | Input, no pull; unused by application |

- Button polling timer: **TIM2, 1.01 ms / 990.1 Hz**.

## 8. RGB LED

Sources: [`MX_TIM3_Init()`](https://github.com/quicr/hactar/blob/main/firmware/ui/Core/Src/main.c#L410),
[`HAL_TIM_MspPostInit()`](https://github.com/quicr/hactar/blob/main/firmware/ui/Core/Src/stm32f4xx_hal_msp.c#L610),
[LED helpers](https://github.com/quicr/hactar/blob/main/firmware/ui/src/led_control.cc#L25), and the
[proposed timer reassignment](https://github.com/quicr/hactar/blob/main/firmware/ui/docs/ui-peripherals-agents.md#L43).

| Color | Pin | Timer channel |
| --- | --- | --- |
| Red | PC6 | TIM3_CH1 |
| Green | PC7 | TIM3_CH2 |
| Blue | PC8 | TIM3_CH3 |

- GPIO: **AF2/TIM3, push-pull, no pull, low GPIO speed**.
- PWM mode: **PWM1**, polarity **high**, pulse **0**, fast mode **disabled**.
- Timer update rate: **5 kHz**; one-pulse mode **disabled** (proposed).

## 9. Timer assignments — proposed

Sources: [`MX_TIM2_Init()` through `MX_TIM6_Init()`](https://github.com/quicr/hactar/blob/main/firmware/ui/Core/Src/main.c#L365)
for baseline prescalers and periods;
[`AudioCallback()`](https://github.com/quicr/hactar/blob/main/firmware/ui/src/app_main.cc#L326) /
[`HAL_TIM_PeriodElapsedCallback()`](https://github.com/quicr/hactar/blob/main/firmware/ui/src/app_main.cc#L602)
for current runtime use; and the
[current-versus-proposed assignment table](https://github.com/quicr/hactar/blob/main/firmware/ui/docs/ui-peripherals-agents.md#L43)
for the TIM3/TIM4 reassignment and TIM5 LED-side-effect removal below.

- Timers: **TIM2–TIM6, APB1**.
- Counter mode: **up**.
- TIM2–TIM5 clock division: **DIV1**.
- Auto-reload preload: **disabled**.
- Prescaler register: **TIMx_PSC**; auto-reload register: **TIMx_ARR**.

```text
PCLK1           = HCLK / APB1 prescaler = 168 MHz / 4 = 42 MHz
TIMxCLK         = 2 × PCLK1 = 2 × 42 MHz = 84 MHz
Counter clock   = TIMxCLK / (PSC + 1)
Update rate     = Counter clock / (ARR + 1)
Update period   = (PSC + 1) × (ARR + 1) / TIMxCLK
```

| Timer / bus | Counter clock equation | Update period equation / result | Use |
| --- | --- | --- | --- |
| TIM2 / APB1 | `84 MHz / (839 + 1)` = **100 kHz** | `(100 + 1) / 100 kHz` = **1.01 ms**, 990.1 Hz | Button polling; startup enabled |
| TIM3 / APB1 | `84 MHz / (83 + 1)` = **1 MHz** | `(199 + 1) / 1 MHz` = **200 µs**, 5 kHz | RGB LED only, CH1/CH2/CH3 |
| TIM4 / APB1 | `84 MHz / (83 + 1)` = **1 MHz** | `(199 + 1) / 1 MHz` = **200 µs**, 5 kHz | UI_READY one-shot, audio triggered |
| TIM5 / APB1 | `84 MHz / (8399 + 1)` = **10 kHz** | `(4999 + 1) / 10 kHz` = **500 ms**, 2 Hz | AI PTT tail; release triggered |
| TIM6 / APB1 | `84 MHz / (16799 + 1)` = **5 kHz** | `(99 + 1) / 5 kHz` = **20 ms**, 50 Hz | Keyboard scan; startup enabled |

- TIM4: **OPM = 1**; callback clears **PC2**.
- TIM5: **AI PTT state only**; no RGB LED callback.
- Software associations: **TIM2 → buttons**, **TIM4 → UI_READY**, **TIM5 → AI PTT**, **TIM6 → keyboard**.
- Timer-channel pins: **TIM3_CH1/CH2/CH3 → PC6/PC7/PC8, AF2**.

## 10. DMA and interrupt mapping

| Transfer | DMA controller / stream / channel | Mode | Data alignment | DMA priority | DMA IRQ priority |
| --- | --- | --- | --- | --- | ---: |
| I2S3 TX | DMA1 / 7 / 0 | Circular | 16-bit | High | 0 |
| I2S3ext RX | DMA1 / 0 / 3 | Circular | 16-bit | High | 0 |
| SPI1 TX | DMA2 / 3 / 3 | Normal | 8-bit | Low | 2 |
| SPI1 RX | DMA2 / 0 / 3 | Normal | 8-bit | Low | 0 |
| USART1 RX | DMA2 / 5 / 4 | Circular | 8-bit | Low | 1 |
| USART1 TX | DMA2 / 7 / 4 | Normal | 8-bit | Low | 1 |
| USART2 RX | DMA1 / 5 / 4 | Circular | 8-bit | Very high | 1 |
| USART2 TX | DMA1 / 6 / 4 | Normal | 8-bit | Very high | 1 |

- Memory increment: **enabled**.
- Peripheral increment: **disabled**.
- DMA FIFO: **disabled**.
- SPI1 RX: **configured, unused by display driver**.
- IRQ subpriorities: **0**.
- SPI1, SPI3, USART1, USART2, TIM2–TIM6 peripheral IRQ priorities: **0**.

Source: [`stm32f4xx_hal_msp.c`](https://github.com/quicr/hactar/blob/main/firmware/ui/Core/Src/stm32f4xx_hal_msp.c#L221),
[`MX_DMA_Init()`](https://github.com/quicr/hactar/blob/main/firmware/ui/Core/Src/main.c#L673),
[`stm32f4xx_it.c`](https://github.com/quicr/hactar/blob/main/firmware/ui/Core/Src/stm32f4xx_it.c#L233).

## 11. Internal peripherals and debug

Sources: [`MX_CRC_Init()`](https://github.com/quicr/hactar/blob/main/firmware/ui/Core/Src/main.c#L207),
[`MX_RNG_Init()`](https://github.com/quicr/hactar/blob/main/firmware/ui/Core/Src/main.c#L301),
[startup initialization](https://github.com/quicr/hactar/blob/main/firmware/ui/Core/Src/main.c#L127),
[`HAL_CRC_MspInit()`](https://github.com/quicr/hactar/blob/main/firmware/ui/Core/Src/stm32f4xx_hal_msp.c#L108),
[`HAL_RNG_MspInit()`](https://github.com/quicr/hactar/blob/main/firmware/ui/Core/Src/stm32f4xx_hal_msp.c#L376),
[`cmox_ll_init()`](https://github.com/quicr/hactar/blob/main/firmware/ui/src/protector.cc#L112),
[MGMT battery/USB message handling](https://github.com/quicr/hactar/blob/main/firmware/ui/src/link_packet_handler.cc#L640), and the
[EV19.2 UI schematic](https://github.com/quicr/hactar/blob/main/hardware/ev19.2/ui.kicad_sch#L1).

- CRC: **initialized**, internal, cryptographic integration enabled.
- RNG: **initialized**, internal, **48 MHz** clock.
- UI ADC: **not initialized**.
- Battery/USB status source: **MGMT USART1 messages**.
- SWDIO: **PA13**.
- SWCLK: **PA14**.
- PH1: **NC**.
