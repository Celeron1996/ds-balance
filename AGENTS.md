# ds-balance — DeepSeek 余额显示器（ESP32-S3 + 1.85" 360x360 触摸屏）

本文件给后续接管本项目的开发者/AI 使用：记录了硬件、环境、架构、踩坑和当前状态。
**新会话先读完本文件，再动手。**

---

## 1. 项目目标

把 `D:\espressif\project\deepseek-usage`（ESP32-S2 + 240x240 无触摸）上的 DeepSeek 余额监控器
移植到 `D:\espressif\project\esp32-s3-touch-lcd-1.85`（Waveshare ESP32-S3-Touch-LCD-1.85：
ESP32-S3 + 1.85" 360x360 ST77916 QSPI 触摸屏）。

功能与参考项目一致：

- 首次开机进入配网模式：开放热点 `DeepSeek-XXXX` + 网页配置 Wi-Fi / DeepSeek API Key；
- 配网成功后显示 `https://api.deepseek.com/user/balance` 的余额，每 10 秒刷新；
- NTP 自动对时（东八区），右上角时钟；
- 余额变化时播放全屏大图 + 吉祥物动画（充钱/花钱/正常三种 GIF）；
- 网页随时可改配置；提供网页“Factory Reset”和触摸/BOOT 键恢复出厂；
- 触摸屏右上角圆形按钮 = 立即刷新余额（短按）、长按 3 秒 = 恢复出厂（仅设置页有 Reset 按钮）。

界面语言沿用参考项目：英文。

---

## 2. 硬件（Waveshare ESP32-S3-Touch-LCD-1.85）

| 资源 | 参数 |
| --- | --- |
| MCU | ESP32-S3（QFN56，rev v0.2），240 MHz，双核 |
| Flash | 16 MB（QIO，80 MHz） |
| PSRAM | 8 MB Octal，80 MHz（`Found 8MB PSRAM device`） |
| 屏幕 | 1.85" 360x360，ST77916，**QSPI**（4 数据线）；**可见区是直径 360 的圆形** |
| 触摸 | CST816S，I2C，地址 0x15 |
| IO 扩展 | TCA9554PWR，I2C 地址 0x20（控制屏/触摸复位） |
| RTC | PCF85063A，I2C 0x51（本项目暂未使用） |
| IMU | QMI8658，I2C 0x6B（本项目暂未使用） |
| 音频 | PCM5101 I2S DAC（本项目暂未使用） |
| 电池 | ADC1 channel 7（GPIO8），分压比约 1/3；界面显示电压 |
| 串口 | **COM5**，USB-Serial/JTAG（VID 303A:1001），烧录+日志共用 |

### 关键引脚

| 信号 | GPIO / 控制 |
| --- | --- |
| LCD SCLK | 40 |
| LCD D0/D1/D2/D3 | 46 / 45 / 42 / 41 |
| LCD CS | 21 |
| LCD RESET | TCA9554 EXIO2（不是 GPIO） |
| LCD 背光 | GPIO5（LEDC，13-bit，5 kHz） |
| 触摸 SDA/SCL | 1 / 3（I2C1） |
| 触摸 INT | 4（本项目用轮询，未接中断） |
| 触摸 RESET | TCA9554 EXIO1 |
| 主 I2C SCL/SDA | 10 / 11（I2C0：TCA9554 / RTC / IMU） |
| 电源键 | GPIO6（低有效） |
| 电源锁存 | GPIO7（开机后必须拉高，否则电池供电会掉电） |
| 电池 ADC | GPIO8 / ADC1_CH7 |

> 引脚来源：`D:\espressif\project\esp32-s3-touch-lcd-1.85\示例程序\ESP32-S3-Touch-LCD-1.85-Demo\ESP-IDF\ESP32-S3-Touch-LCD-1.85-Test\main\` 下的
> `LCD_Driver/ST77916.h`、`Touch_Driver/CST816.h`、`I2C_Driver/I2C_Driver.h`、`PWR_Key/PWR_Key.h`、`BAT_Driver/BAT_Driver.h`。

---

## 3. 开发环境（本机）

| 项目 | 值 |
| --- | --- |
| ESP-IDF | v5.5.1（`D:\espressif\esp-idf\v5.5.1\esp-idf`） |
| IDF_TOOLS_PATH | `D:\espressif\esp-tools` |
| Python venv | `D:\espressif\esp-tools\python_env\idf5.5_py3.11_env` |
| 工具链 | xtensa-esp-elf 14.2.0 |
| 目标芯片 | esp32s3 |
| 串口 | COM5（USB-Serial/JTAG，日志控制台也在这） |

### 每次新开 PowerShell 先激活（务必逐行）

```powershell
Set-ExecutionPolicy -Scope Process -ExecutionPolicy Bypass -Force
$env:IDF_TOOLS_PATH = 'D:\espressif\esp-tools'
$env:IDF_PYTHON_ENV_PATH = 'D:\espressif\esp-tools\python_env\idf5.5_py3.11_env'
. 'D:\espressif\esp-idf\v5.5.1\esp-idf\export.ps1'
```

### 编译 / 烧录 / 监视

```powershell
idf.py set-target esp32s3     # 仅首次，或删除 sdkconfig 后
idf.py build
idf.py -p COM5 flash
idf.py -p COM5 monitor        # 退出：Ctrl + ]
```

- `idf.py flash monitor` 可以一起用；monitor 会占住 COM5，结束用 `Ctrl+]`。
- 板子 USB 口是 ESP32-S3 原生 USB-Serial/JTAG，**没有**外置 USB 转串口芯片；
  `sdkconfig.defaults` 里已设 `CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG=y`，否则看不到日志。
- 用 esptool 直接烧录也支持（自动进下载模式），例如：
  `python -m esptool --chip esp32s3 -p COM5 -b 460800 --before default_reset --after hard_reset write_flash ...`
- 修改 `sdkconfig.defaults` 后需要删除 `sdkconfig` 再 `idf.py build`（Kconfig 只在首次生成时读取）。

---

## 4. 工程结构

```
ds-balance/
├── CMakeLists.txt              project(ds-balance)
├── partitions.csv              nvs/phy_init/factory(8MB)
├── sdkconfig.defaults          S3 / 16MB flash / 8MB octal PSRAM / LVGL / TLS 配置
├── dependencies.lock           LVGL 9.6.0~1 + esp_lvgl_port 2.9.0（从参考工程复制）
├── managed_components/         LVGL / esp_lvgl_port（已从参考工程缓存复制，勿提交 git）
├── resource/                   原始 500x500 GIF（32 帧，30ms/帧，透明底）
├── tools/gif_to_rgb565.py      GIF → RGB565 bin（生成 main/deepseek_*.bin）
├── tools/make_currency_icons.py 生成人民币/美元符号图标（main/currency_*.bin）
└── main/
    ├── CMakeLists.txt
    ├── idf_component.yml
    ├── app.h                   APP_EVT_* 事件定义
    ├── main.c                  app_main + 三界面状态机 + 余额任务 + BOOT 键任务
    ├── board.c/.h              电源锁存/PWR 键、背光 PWM、电池 ADC、EXIO 复位
    ├── i2c_exio.c/.h           I2C0 + TCA9554PWR（新 i2c_master 驱动）
    ├── display.c/.h            QSPI ST77916 + LVGL port + 触摸 indev
    ├── lcd_panel_st77916.c/.h  ST77916 面板驱动（来自官方 demo，改名）
    ├── st77916_vendor_init.h   面板变体 2 的初始化序列（demo ST77916.c 提取）
    ├── cst816.c/.h             CST816S 触摸驱动 + touch_init()
    ├── esp_lcd_touch.c/.h      触摸抽象层（官方旧版，本地内置，避免组件依赖）
    ├── ui.c/.h                 360x360 LVGL 界面 + 动画 + 触摸按钮
    ├── wifi_mgr.c/.h           STA/APSTA、事件上报
    ├── webserver.c/.h          配置网页、表单校验、Captive Portal DNS、/reset
    ├── config_store.c/.h       NVS 命名空间 "dsk"（ssid/pass/key）
    ├── balance.c/.h            DeepSeek HTTPS + cJSON + 网络诊断
    ├── ntp_time.c/.h           SNTP（东八区）
    ├── button.c/.h             BOOT(GPIO0) 短按刷新 / 长按 5s 恢复出厂（硬件备用）
    ├── deepseek_ca.pem         固定 CA 链（TrustAsia 中间证书 + DigiCert G2 根）
    ├── deepseek_*_frames.bin   132x132 RGB565 x 32 帧 x 3 套
    ├── deepseek_*_big.bin      360x360 RGB565 x 1 帧（charge/expend）
    ├── currency_cny.bin        32x52 RGB565 人民币符号 ¥（白底蓝字）
    └── currency_usd.bin        32x52 RGB565 美元符号 $（白底蓝字）
```

### 资源重新生成

```powershell
python tools\gif_to_rgb565.py
python tools\make_currency_icons.py
```

- GIF 输入：`resource/deepseek-normal.gif`、`deepseek-charge.gif`、`deepseek-expend.gif`（500x500，32 帧）。
- 输出：132x132 帧动画（3 套）+ 360x360 charge/expend 大图（各 1 帧），RGB565 小端，白底合成。
- 货币图标：32x52 RGB565，白底、DeepSeek 蓝字；人民币用 U+00A5 `¥`，美元用 `$`。
  **LVGL 内置 Montserrat 字体没有 `¥` 字形**，所以金额行是“符号图标 + 数字 label”的
  flex 容器（`ui.c` 的 `s_amount`），由 `ui.c` 解析 `main.c` 传来的 `CNY 41.06` / `USD 1.23`。
  未知币种会回退为显示原币种代码（隐藏图标）。
- 改 GIF 尺寸时同步修改：`ui.c` 的 `GIF_W/GIF_H/FLASH_W/FLASH_H`、脚本常量、
  `main/CMakeLists.txt` 的 `EMBED_FILES`；改货币图标尺寸时同步修改 `CURRENCY_W/H` 与脚本常量。

---

## 5. 运行逻辑

### 状态机（main.c）

```
上电
 ├─ NVS 无 Wi-Fi → 界面1(AP+网页) → 收到配置 → 界面2 ─成功→ 界面3
 │                                   ↑            └─失败/格式错误→ 回界面1
 └─ NVS 有 Wi-Fi → 界面2 ─成功→ 界面3
                            └─失败→ 界面3(显示 Wi-Fi 异常，持续重连)

界面3：保持 web 服务；断网每 5 秒重连；Wi-Fi 恢复后自动补发 NTP + 余额刷新。
网页 /save 提交新配置 → 回界面2 重配；网页 /reset 或触摸长按/BOOT 长按 → 清 NVS 重启。
```

### 触摸交互

- 界面 3 右侧圆形 ⟳ 按钮：点击 → 入队 `APP_EVT_BUTTON` → 立即刷新余额。
- 设置页底部红色 “Hold 3s: Reset” 按钮：按住 3 秒 → `APP_EVT_FACTORY_RESET`。
- BOOT 键（GPIO0，若板上有该按键）：短按刷新；长按 5 秒恢复出厂。
- 触摸采用 LVGL 轮询（30 ms），未使用 CST816 中断。
- 圆形安全区布局（改 UI 时务必遵守）：
  - 标题居中 `TOP_MID y=26`；时钟 `y=54`；电池居中 `y=76`；
    Wi-Fi 图标 `TOP_MID (95,50)`；金额行（符号图标+数字）`TOP_MID y=100`（font 48）；
    吉祥物 132x132 `TOP_MID y=158`；
  - 状态行 `BOTTOM_MID -44`（宽 240，自动换行）；网址 `BOTTOM_MID -18`；
    刷新按钮 58px `RIGHT_MID (-20,20)`；设置页 Reset 180x42 `BOTTOM_MID -36`；
  - 不要使用全宽标题栏（圆形屏会裁掉左右两端）。

### 网络 / 数据

- Wi-Fi 凭据只存在自己的 NVS 命名空间 `dsk`，Wi-Fi 驱动 `WIFI_STORAGE_RAM`。
- 配网热点名 `DeepSeek-<MAC 后两字节>`，无密码，`http://192.168.4.1`。
- 余额 API：`GET https://api.deepseek.com/user/balance`，`Authorization: Bearer <key>`，
  解析 `balance_infos[0].currency / total_balance`。
- TLS 使用内置固定 CA（`deepseek_ca.pem`），不依赖证书 bundle（原因见参考项目 README 第 6 节）。
- 时钟不合法时先显示 “Syncing time...”，NTP 同步后再请求 HTTPS。

### NVS

命名空间 `dsk`：`ssid`、`pass`、`key`（API Key）。恢复出厂 = `nvs_erase_all` 该命名空间。

---

## 6. 已踩过的坑（重要）

1. **触摸/屏幕复位在 TCA9554 上，不是 GPIO。**
   - EXIO1 = 触摸复位，EXIO2 = LCD 复位；上电时 EXIO 输出全低（复位有效）。
   - 读 ST77916 面板 ID 前必须先释放 EXIO2 复位，否则读回全 0，会选错初始化序列。
   - 正确顺序：I2C0 + EXIO 初始化 → EXIO2 释放复位 → 3 MHz 读寄存器 0x04 →
     80 MHz 建 IO → panel init。
2. **面板有两个变体。**
   - 本板读回 `00 02 7F 7F` → 变体 2 → 使用 `st77916_vendor_init.h` 的
     `vendor_specific_init_new`；若读回 `00 7F 7F 7F` 则用驱动内置默认序列。
3. **Captive Portal DNS 任务栈溢出（已修复）。**
   - 原参考工程 3072 字节栈，在 S3/IDF 5.5 上启动即溢出。
   - 现为 4096，且 512/640 字节包缓冲改为 static。
4. **控制台必须走 USB-Serial/JTAG。**
   - 板上没有 UART 桥；`CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG=y` 必须有。
5. **LVGL 配置必须用 CLIB 分配器**（`CONFIG_LV_USE_CLIB_MALLOC/STRING/SPRINTF`），
   否则 LVGL 静态内存池占内部 DRAM。
6. **PSRAM + mbedTLS**：`CONFIG_SPIRAM=y`、`CONFIG_SPIRAM_MODE_OCT=y`、
   `CONFIG_MBEDTLS_DEFAULT_MEM_ALLOC=y`；DeepSeek 证书链含 RSA-4096。
7. **电源锁存**：电池供电时必须在启动早期把 GPIO7 拉高，否则松开电源键就掉电。
   长按 PWR 键 8 秒且电池电压 > 2.5V 时，软件切断电源（仅电池场景；USB 供电不执行）。
8. **QSPI 面板驱动来自官方 demo**，文件名已改为 `lcd_panel_st77916.*`；
   头文件包含关系不要改回 `esp_lcd_st77916.h`（不存在）。
9. **触摸栈是本地内置的旧版 `esp_lcd_touch`**（官方 demo 版本），
   不依赖 `espressif/esp_lcd_touch` 组件；若以后换新版组件，
   `esp_lvgl_port` 的 `lvgl_port_add_touch` 才可用（当前是自写 indev）。
10. **`idf.py flash` 输出的 `--flash_mode dio` 正常**：镜像头 DIO，bootloader 启动后
    日志会显示 `SPI Mode: QIO`，实际运行在 QIO。
11. **DNS/网页配置的 Wi-Fi 名称含非 ASCII**：网页表单按 UTF-8 处理，SSID 最长 32 字节；
    屏幕字体只有 ASCII，SSID 显示可能不完整，但连接不受影响。
12. **不要假设 `idf.py set-target` 后 `sdkconfig` 已包含所有 defaults**：本工程首次
    set-target 出现过一次 “Missing kconfig option”，再跑一次 build 即恢复。
13. **屏幕是圆形显示区，不是方形。** 1.85" 面板物理分辨率 360x360，但可见区域是一个
    直径 360 的圆，四角不可见。所有 UI 元素必须放在内切圆安全区内：
    - 标题居中（y=26）而不是左对齐；全宽标题栏的左右两端会被圆形边框裁掉；
    - 电池电压居中（y=76），原先靠左会裁掉 “Bat”；
    - 底部网址用短字符串 `cfg http://...`，刷新按钮向内移到右侧 `(-20, 20)`，
      设置页 Reset 按钮底边距改为 `-36`；
    - 改布局后拍屏检查四角是否被圆形边框裁切。
14. **GIF → bin 时不能 `list(ImageSequence.Iterator(im))` 后逐个转换。**
    Pillow 的迭代器复用同一个 Image 对象（只做 seek），列表里全是最后一帧的引用，
    转换出来 32 帧完全相同（表现为“GIF 变静态图”）。必须在迭代循环内立即
    `frame.convert("RGBA")` 并转换到 RGB565。

---

## 7. 当前验证状态（2026-11-30）

已在 COM5（USB-Serial/JTAG）完成：

- `idf.py build` 成功；app 大小 `0x52b890` ≈ 5.17 MB，8 MB factory 分区剩余 35%。
- 烧录成功（bootloader + app + partition table）。
- 启动日志确认：
  - 8 MB Octal PSRAM @80 MHz 检测成功，PSRAM 内存测试 OK；
  - `i2c_exio: I2C0 ready`；`board ready`；
  - `panel id read: ESP_OK (00 02 7f 7f)` → 使用变体 2 初始化；
  - `cst816: IC id: 181`，触摸初始化成功；
  - `LCD ready (360x360 QSPI @ 80 MHz)`；
  - 无栈溢出；`setup mode: AP=DeepSeek-D515`，DNS captive portal 已启动；
  - `main_task: Returned from app_main()`，应用正常运行。
- 用户目视确认：屏幕正常显示 Wi-Fi Setup 页面（颜色/方向/背光正确）；
  按住底部 Reset 按钮文字会变为 “Keep holding...”，触摸坐标正确。
- 配网网页：`GET /` 200，表单校验（密码过短）返回错误信息；
  提交测试凭据后保存成功。
- 重启后自动读取 NVS 中的配置并连接 Wi-Fi：`sta ip: 192.168.1.20`；
  再次访问 `http://192.168.1.20/` 返回 200（含 Factory Reset 按钮）。
- NTP：`time synced: ...`。
- TLS：`pinned CA parse: ret=0`。
- 余额：`balance: CNY 41.51`，约每 11 秒自动刷新。
- 圆形界面布局已按内切圆调整：标题/时钟/电池/金额/吉祥物/状态/网址/刷新按钮均可见；
  用户确认右侧刷新按钮点击生效（触摸日志坐标约 `310,206`）。
- 余额变化动画已验证触发：余额从 `CNY 40.92` 降到 `CNY 40.86`，
  日志出现 `balance down: expend scene`（全屏大图 + 花钱动画）。
- GIF 动画修复后 32 帧内容均不相同，正常/充钱/花钱三套动画可循环播放。
- 用户目视确认：圆形布局标题/电池不再被裁切；小吉祥物持续动画；
  余额 40.92→40.86 时的全屏“花钱”大图 + 动画正常。
- 货币符号：CNY 显示为蓝色 `¥` 图标（用户确认大小/位置正常）；USD 映射为 `$` 图标
  （代码已支持，尚无美元余额实测）。余额行不再显示 `CNY`/`USD` 文本。

> 设备当前已保存测试用 Wi-Fi/API Key（未记录在本文件中）。如需清空：
> 网页 Factory Reset、设置页 Reset 长按 3 秒、BOOT 长按 5 秒，或 `idf.py -p COM5 erase-flash`。
> 恢复出厂后首次启动会重新进入 AP 配网模式。

**注意：** 测试期间 2.4GHz Wi-Fi 出现过短暂断连（reason 2/205/201）和一次
`ESP_ERR_HTTP_CONNECT`；重连与重试逻辑均自动恢复。若频繁出现，优先检查路由器
2.4GHz 信号/信道，而不是改代码。

**待人工确认 / 可选优化：**

1. 余额变化动画的实际视觉效果（圆形屏上全屏大图四角被裁属正常）。
2. 若显示方向/颜色不对，调 `display.c`：
   - 颜色反相：`esp_lcd_panel_invert_color(s_panel, true/false)`；
   - 红蓝互换：`rgb_ele_order` 改 `LCD_RGB_ELEMENT_ORDER_BGR`；
   - 镜像/方向：`esp_lcd_panel_mirror()` / `swap_xy()`，并与触摸 `flags` 保持同步。
3. 可选扩展：读取 PCF85063A RTC 作为 NTP 前的时间源；QMI8658 手势/唤醒；
   低电量提示；电池充电状态。

---

## 8. 参考资源

- 参考工程（已完整验证，ESP32-S2）：`D:\espressif\project\deepseek-usage`
  - 其 `README.md` 有详细的 TLS/内存/踩坑记录，**遇到 HTTPS 问题时优先读它**。
  - 业务代码（wifi_mgr、webserver、config_store、balance、ntp_time、button、ui 动画逻辑）基本原样移植。
- 开发板官方资料：`D:\espressif\project\esp32-s3-touch-lcd-1.85`
  - `技术手册\`：ESP32-S3、CST816S、PCF85063A、QMI8658A、PCM5101 数据手册。
  - `硬件资料\ESP32-S3-Touch-LCD-1.85_V2.1.pdf`：原理图。
  - `示例程序\ESP32-S3-Touch-LCD-1.85-Demo\ESP-IDF\ESP32-S3-Touch-LCD-1.85-Test\`：
    官方驱动来源（LVGL 8.3 版本，仅供参考，不要直接整体套用）。

---

## 9. 常用排查命令

```powershell
# 查看当前串口 / USB 设备
[System.IO.Ports.SerialPort]::GetPortNames()
Get-PnpDevice -Class Ports | Select-Object Status, FriendlyName

# 查看分区/镜像大小
idf.py size
idf.py partition-table

# 串口日志过滤（在 monitor 里用 Ctrl+T Ctrl+H 查看菜单；或重定向后过滤）
idf.py -p COM5 monitor
```

> 若要全量擦除：`idf.py -p COM5 erase-flash`（会清掉 Wi-Fi/API Key 和 NVS）。
