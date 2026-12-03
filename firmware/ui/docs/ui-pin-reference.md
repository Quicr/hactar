# UI pin reference

[Interactive reference](../diagram/index.html) · STM32F405 · Directions relative to UI MCU.

## I2C1

| Role | Pin | Mode / AF | Pull | GPIO speed / initial level |
| --- | --- | --- | --- | --- |
| SCL | PB6 | AF4 · open-drain | None | Very high |
| SDA | PB7 | AF4 · open-drain | None | Very high |

## SPI1

| Role | Pin | Mode / AF | Pull | GPIO speed / initial level |
| --- | --- | --- | --- | --- |
| SCK | PA5 | AF5 · push-pull | None | Very high |
| MISO | PA6 | AF5 · push-pull | None | Very high |
| MOSI | PA7 | AF5 · push-pull | None | Very high |

## I2S3 / I2S3ext

| Role | Pin | Mode / AF | Pull | GPIO speed / initial level |
| --- | --- | --- | --- | --- |
| LRCLK / WS | PA15 | AF6 · input | None | Low |
| BCLK / CK | PC10 | AF6 · input | None | Low |
| DAC data / SD | PB5 | AF6 · output | None | Low |
| ADC data / ext_SD | PB4 | AF7 · input | None | Low |

## UART1 / USART1 — MGMT

| Role | Pin | Mode / AF | Pull | GPIO speed / initial level |
| --- | --- | --- | --- | --- |
| TX | PA9 | AF7 · push-pull | None | Very high |
| RX | PA10 | AF7 · push-pull | None | Very high |

## UART2 / USART2 — NET

| Role | Pin | Mode / AF | Pull | GPIO speed / initial level |
| --- | --- | --- | --- | --- |
| TX | PA2 | AF7 · push-pull | None | Very high |
| RX | PA3 | AF7 · push-pull | Down | Very high |

## GPIO OUTPUT

| Role | Pin | Mode / AF | Pull | GPIO speed / initial level |
| --- | --- | --- | --- | --- |
| Display CS | PB3 | Push-pull · active low | None | Low · initially low |
| Display DC | PB8 | Push-pull | None | Low · initially low |
| Display reset | PB9 | Push-pull · active low | None | Low · initially low |
| Display backlight | PA8 | Push-pull · active high | None | Low · initially low |
| Keyboard column 1 | PB11 | Push-pull | None | Low · initially low |
| Keyboard column 2 | PB12 | Push-pull | None | Low · initially low |
| Keyboard column 3 | PB13 | Push-pull | None | Low · initially low |
| Keyboard column 4 | PB14 | Push-pull | None | Low · initially low |
| Keyboard column 5 | PC15 | Push-pull | None | Low · initially low |
| UI_READY · NET | PC2 | Push-pull · TIM4 software callback  | None | Low · initially low |
| UI_STAT · MGMT | PC11 | Push-pull | Down | Medium · initially low |

## GPIO INPUT

| Role | Pin | Mode / AF | Pull | GPIO speed / initial level |
| --- | --- | --- | --- | --- |
| PTT | PC0 | Input · active high | Up | — |
| AI PTT | PC1 | Input · active high | Up | — |
| Headset mic/PTT | PA4 | Input · active low | None | — |
| Plug detect | PB1 | Input | None | — |
| Volume up | PB10 | Input · active high | None | — |
| Volume down | PD2 | Input · active high | None | — |
| BOOT1 · MGMT | PB2 | Input | None | — |
| NET_READY | PC3 | EXTI3 · rising edge | None | — |
| Keyboard row 1 | PC4 | Input | Down | — |
| Keyboard row 2 | PC5 | Input | Down | — |
| Keyboard row 3 | PC9 | Input | Down | — |
| Keyboard row 4 | PC12 | Input | Down | — |
| Keyboard row 5 | PC13 | Input | Down | — |
| Keyboard row 6 | PC14 | Input | Down | — |
| Keyboard row 7 | PB15 | Input | Down | — |

## TIM3 — RGB LED

| Role | Pin | Mode / AF | Pull | GPIO speed / initial level |
| --- | --- | --- | --- | --- |
| Red / CH1 | PC6 | AF2 · push-pull | None | Low |
| Green / CH2 | PC7 | AF2 · push-pull | None | Low |
| Blue / CH3 | PC8 | AF2 · push-pull | None | Low |

## HSE / SWD / BOOT

| Role | Pin | Configuration |
| --- | --- | --- |
| HSE | PH0 | External clock · bypass · 12 MHz |
| SWDIO | PA13 | SWD · bidirectional |
| SWCLK | PA14 | SWD · input |
| BOOT0 · MGMT | BOOT0 | Dedicated boot input |
| NC | PH1 | Not configured |

## I2S3 / I2S3ext — DMA1

| Role | Pin | Stream | Channel | Direction | Mode / width / priority |
| --- | --- | --- | --- | --- | --- |
| I2S3 TX | PB5 | 7 | 0 | Memory → peripheral | Circular · 16-bit · high |
| I2S3ext RX | PB4 | 0 | 3 | Peripheral → memory | Circular · 16-bit · high |

## SPI1 — DMA2

| Role | Pin | Stream | Channel | Direction | Mode / width / priority |
| --- | --- | --- | --- | --- | --- |
| TX | PA7 | 3 | 3 | Memory → peripheral | Normal · 8-bit · low |
| RX | PA6 | 0 | 3 | Peripheral → memory | Normal · 8-bit · low |

## UART1 / USART1 — DMA2

| Role | Pin | Stream | Channel | Direction | Mode / width / priority |
| --- | --- | --- | --- | --- | --- |
| TX | PA9 | 7 | 4 | Memory → peripheral | Normal · 8-bit · low |
| RX | PA10 | 5 | 4 | Peripheral → memory | Circular · 8-bit · low |

## UART2 / USART2 — DMA1

| Role | Pin | Stream | Channel | Direction | Mode / width / priority |
| --- | --- | --- | --- | --- | --- |
| TX | PA2 | 6 | 4 | Memory → peripheral | Normal · 8-bit · very high |
| RX | PA3 | 5 | 4 | Peripheral → memory | Circular · 8-bit · very high |
