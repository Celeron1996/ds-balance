# 引脚确认表（以官方 ESP-IDF 示例为准）

原理图工程仓库：<https://github.com/Celeron1996/JLCEDA_Waveshare-ESP32-S3-Touch-LCD-1.85>

来源：`D:\espressif\project\esp32-s3-touch-lcd-1.85\示例程序\ESP32-S3-Touch-LCD-1.85-Demo\ESP-IDF\ESP32-S3-Touch-LCD-1.85-Test\main\`

同时对照 `ESP32-S3-Touch-LCD-1.85_V2.1.pdf` 原理图。

## ESP32-S3R8 关键引脚（U5 符号引脚号）

| U5 pin | 符号名 | GPIO / 功能 | 网标 |
| --- | --- | --- | --- |
| 45 | MTDO | GPIO40 | LCD_SCK |
| 46 | VDD3P3_CPU | 电源 | 3V3 |
| 47 | MTDI | GPIO41 | LCD_SDA3 |
| 48 | MTMS | GPIO42 | LCD_SDA2 |
| 51 | GPIO45 | GPIO45 | LCD_SDA1 |
| 52 | GPIO46 | GPIO46 | LCD_SDA0 |
| 43 | GPIO38 | GPIO38 | I2S_LRCK |
| 44 | MTCK | GPIO39 | MIC_SD |
| 36 | SPICLK_N | GPIO48 | I2S_BCK |
| 37 | SPICLK_P | GPIO47 | I2S_DIN |
| 21 | XTAL_32K_P | GPIO15 | MIC_SCK |
| 22 | XTAL_32K_N | GPIO16 | SD_MISO |
| 23 | GPIO17 | GPIO17 | SD_MOSI |
| 19 | GPIO14 | GPIO14 | SD_SCLK |
| 24 | GPIO18 | GPIO18 | LCD_TE |
| 27 | GPIO21 | GPIO21 | LCD_CS |
| 11 | GPIO6 | GPIO6 | KEY_BAT |
| 12 | GPIO7 | GPIO7 | BAT_CONTROL |
| 13 | GPIO8 | GPIO8 | BAT_ADC |
| 14 | GPIO9 | GPIO9 | RTC_INT |
| 15/16 | GPIO10/11 | I2C | SCL/SDA |
| 29 | VDD_SPI | SPI Flash 电源 | VDD_SPI |
| 30-35 | SPIHD/SPIWP/SPICS0/SPICLK/SPIQ/SPID | SPI Flash | 同名 |

> 注意：46 是 `VDD3P3_CPU` 电源脚，不能接 LCD_SDA3；GPIO41/42 分别在 47/48 脚（MTDI/MTMS）。

## LCD / 触摸

| 信号 | GPIO / 控制 | 示例文件 |
| --- | --- | --- |
| LCD SCK | GPIO40 | `LCD_Driver/ST77916.h` |
| LCD D0 | GPIO46 | 同上 |
| LCD D1 | GPIO45 | 同上 |
| LCD D2 | GPIO42 | 同上 |
| LCD D3 | GPIO41 | 同上 |
| LCD CS | GPIO21 | 同上 |
| LCD TE | GPIO18 | 同上 |
| LCD BL | GPIO5（LEDC） | 同上 |
| LCD RST | **TCA9554 EXIO2**（P1） | `ST77916.c:201-203` |
| 触摸 SDA | GPIO1 | `Touch_Driver/CST816.h` |
| 触摸 SCL | GPIO3 | 同上 |
| 触摸 INT | GPIO4 | 同上 |
| 触摸 RST | **TCA9554 EXIO1**（P0） | `CST816.c:154-156` |

## TF 卡

| 信号 | GPIO / 控制 |
| --- | --- |
| CLK | GPIO14 |
| CMD / MOSI | GPIO17 |
| D0 / MISO | GPIO16 |
| D1 / D2 | NC（1-bit 模式） |
| DAT3 / CS | **TCA9554 EXIO3**（P2） |

> 注意：示例 `SD_MMC.h` 里还有 `#define CONFIG_SD_Card_D3 21`，但 `SD_MMC.c` 并未使用；GPIO21 实际是 LCD_CS。**不要**把 SD DAT3 接到 GPIO21，按原理图接 EXIO3。

## I2C / 传感器 / RTC / IO 扩展

| 器件 | 地址 | 连接 |
| --- | --- | --- |
| 主 I2C | — | SCL=GPIO10，SDA=GPIO11 |
| TCA9554PWR | 0x20 | SCL/SDA，EXIO1..8 |
| QMI8658A | 0x6B | SCL/SDA，INT1=EXIO5，INT2=EXIO4 |
| PCF85063ATL | 0x51 | SCL/SDA，INT=GPIO9 |

TCA9554 端口映射（P0=EXIO1 … P7=EXIO8）：

| 端口 | 功能 |
| --- | --- |
| P0 / EXIO1 | TP_RST |
| P1 / EXIO2 | LCD_RST |
| P2 / EXIO3 | SD_CS（DAT3） |
| P3 / EXIO4 | IMU_INT2 |
| P4 / EXIO5 | IMU_INT1 |
| P5 / EXIO6 | 备用 Extend_IO6 |
| P6 / EXIO7 | Extend_IO7 |
| P7 / EXIO8 | Extend_IO8 |

## 电源 / 电池

| 信号 | GPIO |
| --- | --- |
| PWR 按键输入 | GPIO6 |
| PWR 锁存控制 | GPIO7 |
| 电池 ADC | GPIO8（ADC1_CH7，分压约 1/3） |

## 音频 / 麦克风

| 信号 | GPIO |
| --- | --- |
| I2S BCLK（PCM5101） | GPIO48 |
| I2S LRCK（PCM5101） | GPIO38 |
| I2S DIN（PCM5101） | GPIO47 |
| PCM5101 MCLK | NC |
| PCM5101 SCK | **GND**（无 MCLK 时接地，不是 I2S_BCK） |
| MIC BCLK | GPIO15 |
| MIC WS | GPIO2 |
| MIC DIN | GPIO39 |

## USB / UART / 按键

| 信号 | GPIO |
| --- | --- |
| USB D- | GPIO19 |
| USB D+ | GPIO20 |
| UART TXD | GPIO43 |
| UART RXD | GPIO44 |
| BOOT / Key2 | GPIO0（低有效，10K 上拉） |
| RESET / Key3 | CHIP_PU，10K 上拉，按键到 GND |

## LCD FPC J4 引脚（按 PDF 39 针 + 2 个固定脚）

| J4 pin | 信号 | J4 pin | 信号 |
| --- | --- | --- | --- |
| 1 | GND | 21 | NC（D7） |
| 2 | LEDK | 22 | NC（D6） |
| 3 | LEDA | 23 | NC（D5） |
| 4 | GND | 24 | NC（D4） |
| 5 | NC（CP） | 25 | LCD_SDA3（D3） |
| 6 | NC（CN） | 26 | LCD_SDA2（D2） |
| 7 | GND | 27 | LCD_SDA1（D1） |
| 8 | NC（D0P） | 28 | LCD_SDA0（D0） |
| 9 | NC（D0N） | 29 | LCD_CS |
| 10 | GND | 30 | LCD_SCK（RD/SCL） |
| 11 | 3V3（IM0） | 31 | GND（WR） |
| 12 | 3V3（IM1） | 32 | GND（DCX） |
| 13 | GND（IM2） | 33 | GND |
| 14 | 3V3（IOVCC） | 34 | TP_SCL |
| 15 | 3V3（VCC） | 35 | TP_SDA |
| 16 | GND（VS） | 36 | TP_RST |
| 17 | GND（HS） | 37 | TP_INT |
| 18 | LCD_TE | 38 | 3V3（TP_VCC） |
| 19 | LCD_RST | 39 | GND |
| 20 | GND | 40/41 | GND（固定/屏蔽脚） |

> 注意：J4 的 QSPI 数据脚从 **25 脚**开始（25=SDA3，26=SDA2，27=SDA1，28=SDA0，29=CS，30=SCK），不是 26~31。触摸脚是 34~38（34=TP_SCL，35=TP_SDA，36=TP_RST，37=TP_INT，38=TP_VCC）。之前整体偏移一位，已按 PDF 修正。

## 已修正的原理图项

- U5 ESP32-S3R8：46/47/48 脚修正为 `VDD3P3_CPU=3V3`、`MTDI/GPIO41=LCD_SDA3`、`MTMS/GPIO42=LCD_SDA2`（原先把 46/47 当成 SDA3/SDA2）。
- U11 TCA9554：P3→IMU_INT2、P4→IMU_INT1、P5→Extend_IO6（原先把 P4/P5 当成 INT2/INT1）。
- J4 FPC：QSPI/触摸脚整体从 26~31、35~39 修正为 **25~30、34~38**；39 脚改为 GND；11/12/14/15/38 接 3V3，13/16/17/31/32/33/39/40/41 接 GND，5/6/8/9/21~24 标 NC。
- U9 PCM5101：SCK 由 I2S_BCK 改为 GND；OUTL/OUTR 经 R47/R51 470R 串联到 `PCM_AUDIO_L/R`，不再直连。
- U8 APA2068：`BYPASS` 只保留 C41 到 GND（去掉 R41/R56 上拉 5V）；`MUTE`、pin8 接地；`VOLUME` 由 R56 1K / R41 10K 分压到 `VOL_SET`。
- 电源路径按 PDF 重排：`VBAT → Q1(AO3401) → PWR_SW → Q2(AO3401) → VCC`；`KEY_BAT` 只做 GPIO6 检测，`BAT_CONTROL`(GPIO7) 经 R7 1K 驱动 T1，T1 拉低 `KEY_GATE` 锁存 Q1；R2 100K 为 Q1 栅极上拉，R12 100K 为 Q2 栅极下拉。
- 按键：Key1 改为 `GND ↔ KEY_SW`，D1/D4 组成二极管或门；D1 阳极 `KEY_SW`、阴极 `KEY_BAT`，D4 阳极 `KEY_SW`、阴极 `KEY_GATE`。
- 充电指示：R6 27K 改为 `VBAT → LED1(A)`，LED1(K) → ETA6098 `STAT`；R68 1.2K 改为 `VBAT → BAT_CONTROL`，Q4 低边驱动 LED3（`VBAT → LED3 → R69 → Q4 → GND`）。LED3 的 A/K 按 PDF 符号接（K=VBAT、A=R69）；若实物不亮，优先核对 LED 封装的 A/K 定义。
- 背光：R13 10R 为 `3V3 → LEDA`；LEDK 由 Q3 漏极下拉，R14 100K 到 GND；R15 1K 串在 `BL_PWM → BL_PWM_G`。
- 天线：R18 0R 连接 `LNA_IN ↔ ANT`（J6 U.FL / J8 天线焊盘）。
- 连接器固定脚：J1/J2/J7/J9 的 3/4 或 5/6 固定脚接 GND；J6/J8/J10 屏蔽/固定脚接 GND；Key2/Key3 的 3/4 脚与 1/2 脚并联。

## 网表核对结果

已用 `sch_ManufactureData.getNetlistFile('BOARD_NET', 'Protel2')` 导出并逐网核对，关键网络两端均正确：

- `LCD_SCK=U5-45/J4-30`，`LCD_CS=U5-27/J4-29`，`LCD_SDA0..3=U5-52/51/48/47 → J4-28/27/26/25`。
- `TP_SCL=U5-8/J4-34`，`TP_SDA=U5-6/J4-35`，`TP_RST=J4-36/U11-4`，`TP_INT=U5-9/J4-37`。
- `SD_SCLK=U5-19/TF1-5`，`SD_MOSI=U5-23/TF1-3`，`SD_MISO=U5-22/TF1-7`，`SD_CS=TF1-2/U11-6`。
- `I2S_BCK=U5-36/U9-13`，`I2S_DIN=U5-37/U9-14`，`I2S_LRCK=U5-43/U9-15`。
- `VBAT=F1-2/J1-1/Q1-2/R2-2/R5-1/R68-1/LED3-2`；`BATS=U1-6/L1-2/F1-1/C6-1`；`PWR_SW=Q1-3/Q2-3`。
- `KEY_BAT=U5-11/R1-1/D1-2`；`KEY_SW=Key1-2/4/D1-1/D4-1`；`KEY_GATE=Q1-1/T1-3/R2-1/D4-2`；`BAT_CONTROL=U5-12/R7-1/R12-1/R68-2/Q2-1/Q4-1`。
- `DAC_OUTL=U9-6/R47-2`，`PCM_AUDIO_L=R47-1/C37-1/C45-1`；`DAC_OUTR=U9-7/R51-1`，`PCM_AUDIO_R=R51-2/C16-1/C46-1`。
- `LNA_IN=U5-1/R17-1/R18-1`，`ANT=R17-2/R18-2/J6-1/J8-1`。

DRC 结果：**0 error**；`CHECKFLOATPIN=0`、`ONENETNAME=0`；剩余仅网格/属性类 warning（`NETOBJECTONGRID`、`SHOWDANDLING`、`ATTRMATCHCODE`）。

## 仍需按 PDF / 实物复核

- 天线匹配网络目前只保留 R18 0R 与 R17 0R 两路；PDF 的 C15/C16/C26/C49/R42 π 型匹配未完整复刻。
- ETA6098 的充电电流档位（R8 360K 固定为约 0.5A）与 PDF 的 R7-ISET 档位表未逐一比对。
- APA2068 的 `VOLUME` 分压值按 PDF 的 1K/10K 估算；如需精确音量，按实际阻值调整 R41/R56。
- MIC 的 LR 脚在 PDF 中接 `MIC_LRCK_U`，与常见 ICS-43434 的静态 LR 选择不同；以实物/PDF 为准。
- J4 符号较长，当前底部与图框标题栏有轻微视觉重叠；不影响网表/DRC，可在 GUI 中整体上移或换 A3 图框。
