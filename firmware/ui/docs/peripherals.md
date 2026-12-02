# UI processor: peripheral connections and configuration

## Connection overview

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
 RGB LED            <--------- PC6/PC7/PC8 (TIM3 alternate functions configured)
 External clock     ---------> PH0 / HSE input, 12 MHz assumed
 SWD debugger       <--------> PA13/PA14 + reset
```

## 1. MCU clock tree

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

| Clock / label | Equation | Current values / result |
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

| Signal | UI pin | Direction | Configuration |
| --- | --- | --- | --- |
| SCK | PA5 | Output | SPI1 AF5 |
| MOSI | PA7 | Output | SPI1 AF5 |
| MISO | PA6 | Input | SPI1 AF5 |
| Chip select | PB3 (`DISP_CS`) | Output | GPIO, active low, software controlled |
| Data/command | PB8 (`DISP_DC`) | Output | GPIO, low = command, high = data |
| Reset | PB9 (`DISP_RST`) | Output | GPIO, active low |
| Backlight | PA8 (`DISP_BL`) | Output | GPIO, active high, PWM disabled |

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

| Device | 7-bit address | HAL address argument | Firmware use |
| --- | --- | --- | --- |
| ES8311 | `0x18` | `0x30` (`0x18 << 1`) | Register configuration, ADC/DAC volume, reset and clock setup |
| M24C02 EEPROM | `0x50` | `0xA0` (`0x50 << 1`) | 256-byte configuration storage; version at offset 0, 16-byte SFrame key at offset 16 |

- EEPROM driver page size: **16 bytes**.
- EEPROM driver write delay: **10 ms**.

## 4. Audio: ES8311 on I2S3 / I2S3ext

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

- TX/RX buffers, each: **640 words / 1,280 bytes**.
- Half-buffer size: **320 words / 640 bytes**.
- Nominal half-buffer duration: `320 / (8000 × 2)` = **20 ms**.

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

- MCLK: **12 MHz
- Calculated internal clock: `12 MHz / 5 × 8` = **19.2 MHz**.
- Calculated LRCLK: `12 MHz / (1499 + 1)` = **8 kHz**.
- Calculated running BCLK: `12 MHz / 22` = **545.455 kHz**; stop control **enabled**.
- STM32 slot-rate requirement: `8 kHz × 2 × 32` = **512 kHz**.
- Word-width settings: STM32 **16-bit on 32 bit frames**, ES8311 **32-bit**.

## 5. UART links to MGMT and NET

| Setting | MGMT link | NET link |
| --- | --- | --- |
| UI peripheral / handle | USART1 / `huart1` | USART2 / `huart2` |
| TX pin (UI → peer RX) | PA9, AF7 | PA2, AF7 |
| RX pin (peer TX → UI) | PA10, AF7, no pull | PA3, AF7, pull-down |
| Baud | **1,000,000** | **460,800** |
| Wire format | **8E1** | **8N1** |
| HAL word-length setting | 9 bits including parity: 8 data + even parity | 8 data, no parity |
| Other settings | TX/RX enabled, 16× oversampling, no RTS/CTS | TX/RX enabled, 16× oversampling, no RTS/CTS |
| RX / TX buffers | 1,024 / 1,024 bytes | 2,048 / 2,048 bytes |
| Receive method | Circular receive-to-idle DMA | Circular receive-to-idle DMA |
| Transmit method | Normal-mode DMA | Normal-mode DMA |

### Management MCU control pins

| Signal | UI pin | Configuration |
| --- | --- | --- |
| UI_STAT | PC11 | Output to MGMT, push-pull, pull-down, initially low |
| BOOT0 | Dedicated BOOT0 pin | Input from MGMT |
| BOOT1 (`UI_BOOT1`) | PB2 | Input from MGMT, no pull |

## 6. Keyboard, buttons, and sideband GPIO

### Keyboard matrix

- Interface: **GPIO matrix**, Q10 keyboard, **5 columns × 7 rows**.

| Signal group | Pins, in index order | Configuration |
| --- | --- | --- |
| Columns 1–5 | PB11, PB12, PB13, PB14, PC15 | Push-pull outputs, no pull; initially low |
| Rows 1–7 | PC4, PC5, PC9, PC12, PC13, PC14, PB15 | Inputs- internal pull-downs |

- Scan timer: **TIM6, 20 ms / 50 Hz**.
- Debounce: **200 ms**.
- Repeat interval: **300 ms**.

### Discrete inputs and control lines

| Signal | Pin | Firmware configuration / use |
| --- | --- | --- |
| PTT button | PC0 | Input, pull-up; `Button` configured active high, zero debounce |
| AI PTT button | PC1 | Input, pull-up; `Button` configured active high, zero debounce |
| Headset mic/PTT IO | PA4 | Digital input, no pull; active low, zero debounce |
| Volume up | PB10 | Input, no pull; active high, 20 ms debounce, 100 ms repeat |
| Volume down | PD2 | Input, no pull; active high, 20 ms debounce, 100 ms repeat |
| Plug detect | PB1 | Input, no pull; unused by application |
| UI_READY | PC2 | Push-pull output, no pull, initially low; raised in audio callback, lowered by TIM3 |
| NET_READY | PC3 | Rising-edge EXTI input, no pull; EXTI3 NVIC/handler not configured |

- Button polling timer: **TIM2, 1.01 ms / 990.1 Hz**.

### RGB LED

| Color | Pin | Timer channel |
| --- | --- | --- |
| Red | PC6 | TIM3_CH1 |
| Green | PC7 | TIM3_CH2 |
| Blue | PC8 | TIM3_CH3 |

- GPIO: **AF2/TIM3, push-pull, no pull, low GPIO speed**.
- PWM mode: **PWM1**, polarity **high**, pulse **0**, fast mode **disabled**.
- Timer update rate: **5 kHz**; one-pulse mode **single**.

## 7. Timer assignments

- Initialized timers: **TIM2–TIM6, APB1**.
- Counter mode: **up**.
- Clock division: **DIV1**.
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
| TIM3 / APB1 | `84 MHz / (83 + 1)` = **1 MHz** | `(199 + 1) / 1 MHz` = **200 µs**, 5 kHz | UI_READY one-shot; RGB PWM configuration |
| TIM4 / APB1 | `84 MHz / (8399 + 1)` = **10 kHz** | `(4999 + 1) / 10 kHz` = **500 ms**, 2 Hz | PTT tail; not started |
| TIM5 / APB1 | `84 MHz / (8399 + 1)` = **10 kHz** | `(4999 + 1) / 10 kHz` = **500 ms**, 2 Hz | AI PTT tail; release triggered |
| TIM6 / APB1 | `84 MHz / (16799 + 1)` = **5 kHz** | `(99 + 1) / 5 kHz` = **20 ms**, 50 Hz | Keyboard scan; startup enabled |


## 8. DMA and interrupt mapping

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

Source: [`stm32f4xx_hal_msp.c`](../Core/Src/stm32f4xx_hal_msp.c),
[`MX_DMA_Init()`](../Core/Src/main.c), [`stm32f4xx_it.c`](../Core/Src/stm32f4xx_it.c).

## 9. Internal peripherals, battery reporting, and debug

- CRC: **initialized**, internal, cryptographic integration enabled.
- RNG: **initialized**, internal, **48 MHz** clock.
- UI ADC: **not initialized**.
- Battery/USB status source: **MGMT USART1 messages**.
- SWDIO: **PA13**.
- SWCLK: **PA14**.
- Debug clock speed: **unknown**.
- PH1: **NC**.

## Unverified hardware configuration

- Installed board revision / connector pinouts / peer GPIO mappings: **unknown**.
- Clock source / tolerance / measured MCLK: **unknown**.
- Measured audio slot timing / framing: **unknown**.
- I2C pull-up resistance / bus capacitance: **unknown**.
- Physical EEPROM page size / write-cycle time: **unverified**.
- Analog audio routing / gain components: **unknown**.
- Switch idle levels / effective LED output: **unverified**.
- Measured panel scan rate / UI refresh rate: **unknown**.
- NRST board routing: **unverified**.
