# ds-balance — DeepSeek 余额显示器（ESP32-S3 + 1.85" 360x360 圆形触摸屏 + TF 卡 GIF）

本文件给后续接管本项目的开发者/AI 使用：记录了硬件、环境、架构、踩坑和当前状态。
**新会话先读完本文件，再动手。**

---

## 1. 项目目标

把 `D:\espressif\project\deepseek-usage`（ESP32-S2 + 240x240 无触摸，GIF 内编在 flash）上的
DeepSeek 余额监控器移植到 `D:\espressif\project\esp32-s3-touch-lcd-1.85`
（Waveshare ESP32-S3-Touch-LCD-1.85：ESP32-S3 + 1.85" 360x360 圆形 ST77916 QSPI 触摸屏）。

功能：

- 首次开机进入配网模式：开放热点 `DeepSeek-XXXX` + 网页配置 Wi-Fi / DeepSeek API Key；
- 配网成功后显示 `https://api.deepseek.com/user/balance` 的余额，每 10 秒刷新；
- NTP 自动对时（东八区），右上角时钟；
- 余额变化时从 **TF 卡**读取 GIF 播放动画：
  - 先全屏播放“变化大图 GIF”**完整一轮**；
  - 紧接着吉祥物位置播放“变化小图 GIF”**完整一轮**；
  - 然后回到 normal GIF 无限循环；
- 配网网页可上传自定义 GIF（5 个槽位，均可选），上传即替换对应目录中的旧 GIF；
- 网页随时可改配置；提供网页“Factory Reset”和触摸/BOOT 键恢复出厂；
- 触摸屏右侧圆形 ⟳ = 立即刷新余额；设置页 “Hold 3s: Reset” = 恢复出厂；
- 界面英文；可见区域为圆形，所有 UI 在直径 360 的内切圆安全区内。

---

## 2. 硬件（Waveshare ESP32-S3-Touch-LCD-1.85）

| 资源 | 参数 |
| --- | --- |
| MCU | ESP32-S3（QFN56，rev v0.2），240 MHz，双核 |
| Flash | 16 MB（QIO，80 MHz） |
| PSRAM | 8 MB Octal，80 MHz（`Found 8MB PSRAM device`） |
| 屏幕 | 1.85" 360x360，ST77916，**QSPI**（4 数据线）；**可见区是直径 360 的圆形** |
| 触摸 | CST816S，I2C，地址 0x15 |
| IO 扩展 | TCA9554PWR，I2C 地址 0x20（屏/触摸复位、SD DAT3） |
| TF 卡 | SDMMC **1-bit**：CLK=GPIO14，CMD=GPIO17，D0=GPIO16；DAT3/CD 由 TCA9554 IO3 拉高 |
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
| TF CLK/CMD/D0 | 14 / 17 / 16 |
| TF DAT3/CD | TCA9554 IO3（原理图网络名 `SD_CS`，**必须为高**） |

> 引脚来源：`D:\espressif\project\esp32-s3-touch-lcd-1.85\示例程序\ESP32-S3-Touch-LCD-1.85-Demo\ESP-IDF\ESP32-S3-Touch-LCD-1.85-Test\main\`
> 及 `硬件资料\ESP32-S3-Touch-LCD-1.85_V2.1.pdf` 原理图/GPIO 表。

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

- 板子 USB 口是 ESP32-S3 原生 USB-Serial/JTAG，**没有**外置 USB 转串口芯片；
  `sdkconfig.defaults` 已设 `CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG=y`。
- 修改 `sdkconfig.defaults` 后需要删除 `sdkconfig` 再 `idf.py build`（Kconfig 只在首次生成时读取）。
- 全量擦除：`idf.py -p COM5 erase-flash`（会清掉 Wi-Fi/API Key 和 NVS）。
- 只清 NVS（保留 app，重新进入配网 AP）：
  `python -m esptool --chip esp32s3 -p COM5 -b 460800 --before default_reset --after hard_reset erase_region 0x9000 0x6000`

---

## 4. 工程结构

```
ds-balance/
├── CMakeLists.txt              project(ds-balance)
├── partitions.csv              nvs / otadata / phy_init / ota_0(7MB) / ota_1(7MB)
├── sdkconfig.defaults          S3 / 16MB flash / 8MB octal PSRAM / LVGL GIF+FS / FATFS LFN / TLS / OTA rollback
├── dependencies.lock           LVGL 9.6.0~1 + esp_lvgl_port 2.9.2
├── managed_components/         LVGL / esp_lvgl_port（从参考工程缓存复制，勿提交 git）
├── resource/                   原始 500x500 GIF（32 帧，30ms/帧，透明底）
│   └── optimized/              按显示尺寸优化的 GIF（132x132 / 360x360，白底，用于上传到 TF 卡）
├── patches/lvgl_gif_turbo/     LVGL 9.6 GIF Turbo 补丁的完整 lv_gif.c / gif.c
├── tools/apply_gif_turbo_patch.py 应用/校验 Turbo 补丁（--check 校验，--warn 只告警）
├── tools/make_sd_gifs.py       生成 resource/optimized/*.gif
├── tools/make_currency_icons.py 生成人民币/美元符号图标（main/currency_*.bin）
└── main/
    ├── CMakeLists.txt
    ├── idf_component.yml
    ├── app.h                   APP_EVT_* 事件定义
    ├── main.c                  app_main + 三界面状态机 + 余额任务 + BOOT 键任务 + SD 重挂载
    ├── board.c/.h              电源锁存/PWR 键、背光 PWM、电池 ADC、EXIO 复位辅助
    ├── i2c_exio.c/.h           I2C0 + TCA9554PWR（新 i2c_master 驱动）
    ├── sdcard.c/.h             TF 卡挂载（40MHz→20MHz 回退）、五槽位扫描、运行时重挂载
    ├── display.c/.h            QSPI ST77916 + LVGL port + 触摸 indev
    ├── lcd_panel_st77916.c/.h  ST77916 面板驱动（来自官方 demo，改名）
    ├── st77916_vendor_init.h   面板变体 2 的初始化序列（demo ST77916.c 提取）
    ├── cst816.c/.h             CST816S 触摸驱动 + touch_init()
    ├── esp_lcd_touch.c/.h      触摸抽象层（官方旧版，本地内置，避免组件依赖）
    ├── ui.c/.h                 圆形 LVGL 界面 + 金额动画 + TF 卡 GIF 场景 + 触摸按钮 + OTA 进度页
    ├── wifi_mgr.c/.h           STA/APSTA、事件上报
    ├── webserver.c/.h          配置网页、表单校验、Captive Portal DNS、/reset、/upload、/ota
    ├── ota.c/.h                OTA 写入/校验/切换启动分区/回滚确认
    ├── config_store.c/.h       NVS 命名空间 "dsk"（ssid/pass/key）
    ├── balance.c/.h            DeepSeek HTTPS + cJSON + 网络诊断
    ├── ntp_time.c/.h           SNTP（东八区）
    ├── button.c/.h             BOOT(GPIO0) 短按刷新 / 长按 5s 恢复出厂（硬件备用）
    ├── deepseek_ca.pem         固定 CA 链（TrustAsia 中间证书 + DigiCert G2 根）
    ├── currency_cny.bin        32x52 RGB565 人民币符号 ¥（白底蓝字）
    └── currency_usd.bin        32x52 RGB565 美元符号 $（白底蓝字）
```

### TF 卡 GIF 目录（根目录）

```
/sdcard/normal/         normal GIF（无限循环）
/sdcard/decrease-big/   余额减少时的全屏 GIF（播一轮）
/sdcard/decrease/       余额减少时的吉祥物 GIF（播一轮）
/sdcard/increase-big/   余额增加时的全屏 GIF（播一轮）
/sdcard/increase/       余额增加时的吉祥物 GIF（播一轮）
```

- 每个目录只保留 **一张 GIF**（`sdcard_find_gif()` 取目录中第一个 `*.gif`）。
- 网页上传会删除该目录下所有旧 GIF，再写入 `animation.gif`。
- 目录/文件缺失时：normal 留空；变化大图缺失则跳过大图；变化小图缺失则直接回 normal。
- 当前卡上的默认文件已被上传替换为 `animation.gif`（内容为优化后的 132/360 版本）。

### 资源重新生成

```powershell
python tools\make_sd_gifs.py        # 生成 resource/optimized/*.gif（132/360，白底）
python tools\make_currency_icons.py # 生成 main/currency_*.bin（¥ / $）
```

- 原始 GIF：`resource/deepseek-normal.gif`、`deepseek-expend.gif`、`deepseek-charge.gif`
  （500x500，32 帧，30ms/帧，透明底）。
- 优化版由脚本合成白底并缩放到显示尺寸：小图 132x132，大图 360x360；
  脚本还会给每帧补齐局部色板（AnimatedGIF 循环重启的要求）。
  **不要直接把 500x500 原图放到小图槽位**：S3 解码 500x500 很慢
  （实测大图一轮约 11 秒、小图一轮约 24 秒）；132/360 优化版在 `-O2` 下
  大图一轮约 5.9 秒、小图约 1.3 秒。
- 货币图标：32x52 RGB565，白底、DeepSeek 蓝字；人民币 U+00A5 `¥`，美元 `$`。
  LVGL 内置 Montserrat 没有 `¥` 字形，金额行是“符号图标 + 数字 label”的 flex 容器
  （`ui.c` 的 `s_amount`），解析 `CNY 41.06` / `USD 1.23`；未知币种回退为显示原币种代码。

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

### 余额变化 GIF 场景（ui.c）

1. `balance_task` 检测到余额变化（按分比较）→ `ui_balance_flash_update(charge/expend, text)`。
2. 显示全屏 overlay，加载对应 `*-big` GIF，`loop_count=1`，**播完一轮**后收到 `LV_EVENT_READY`。
3. 30 ms 一次性定时器里关闭大图、切到吉祥物位置，加载对应小图 GIF，`loop_count=1`，
   同时 500 ms 后金额以滑动/淡入动画更新；小图**播完一轮**后切回 `normal` GIF（无限循环）。
4. `ui_set_special_gif_done_cb` 在场景结束后通知 `balance_task` 立即复查余额。
5. 余额任务在场景播放期间**跳过例行刷新**（循环开头 + HTTPS 请求返回后各检查一次
   `ui_balance_scene_active()`），避免 10 秒刷新取消场景。
6. 场景中金额字段保持旧值，直到大图结束、小图开始后才滑入新值。

关键实现注意：

- `lv_gif_set_src(gif, NULL)` 内部会 `lv_timer_resume()` 后再关闭解码器；如果此时不立即
  `lv_gif_pause(gif)`，定时器会在已关闭的 GIF 上调用 `GIF_playFrame()` 导致
  `InstrFetchProhibited` 崩溃。`gif_load()`/`stop_scene_locked()`/`ui_gifs_suspend()` 都已加上 pause。
- **不要在 `LV_EVENT_READY` 回调里直接切换源**：用 30 ms 一次性定时器延迟执行，否则会
  在 GIF 自己的定时器回调里释放 draw buffer，产生 use-after-free。
- 大图 overlay 是白色全屏；GIF 通过 `LV_IMAGE_ALIGN_CONTAIN` 适配 360x360（小图用
  `LV_IMAGE_ALIGN_CONTAIN_DOWNSCALE` 适配 132x132，不放大）。
- GIF widget 使用 LVGL 9.6 内置 `lv_gif`，默认 ARGB8888（保留透明）；文件通过
  LVGL stdio FS `S:/...` 读取，映射到 FATFS `/sdcard`。

### 触摸交互

- 界面 3 右侧圆形 ⟳ 按钮：点击 → `APP_EVT_BUTTON` → 立即刷新余额。
  - 按下时按钮缩放，点击时刷新图标旋转 360°；
  - 同时屏幕中心弹出 108px 圆形加载卡片（64px spinner），按钮半透明并禁用点击；
  - 手动刷新结束（成功/失败/无网络/场景占用跳过）后自动隐藏加载条并恢复按钮；
  - `s_manual_refresh` 由 app 任务置位、`balance_task` 消费，避免重复触发；
  - `s_fetch_inflight` 表示已有 HTTPS 请求在途：此时点击只显示加载条/禁用按钮，
    不再排队第二个请求，当前请求结束后统一隐藏；
  - 手动请求 HTTP 超时 5 s、自动刷新 8 s、NTP 等待上限 5 s，避免加载条长时间停留。
- 设置页底部 “Hold 3s: Reset”：按住 3 秒 → `APP_EVT_FACTORY_RESET`。
- BOOT 键（GPIO0，若板上存在）：短按刷新；长按 5 秒恢复出厂。
- 触摸 LVGL 轮询（30 ms），未使用 CST816 中断。按下/松开时串口打印
  `display: touch down: x,y` / `touch up`，便于校准。

### 配网网页 / GIF 上传

- 页面：`http://192.168.4.1`（AP）或设备 STA IP。
- 表单：SSID / 密码 / API Key + 5 个可选 GIF 文件输入。
- NVS 中已有 Wi-Fi/API 配置时，SSID、密码、API Key 输入框都可以留空（页面不再有 `required`）：
  - SSID 留空：沿用已保存的 SSID；密码留空则沿用已保存密码，填了则只更新密码；
  - SSID 与已保存 SSID 相同且密码留空：沿用已保存密码（不会误改成开放网络）；
  - 改成一个新 SSID 且密码留空：按开放网络保存；
  - API Key 留空：沿用已保存 Key；填了就校验并更新；
  - 全部留空：返回 “Configuration unchanged”，不重连、不改配置；
  - 只改 API Key：保存后直接触发一次余额刷新，不重启 Wi-Fi；
  - 首次配网（NVS 无 Wi-Fi 或 API Key）仍然要求填写缺少的字段。
- GIF 上传接口：`POST /upload?slot=<normal|decrease-big|decrease|increase-big|increase>`，
  body 为原始 GIF（Content-Type 任意），上限 8 MB。服务端做结构校验：GIF87a/89a、
  全局/局部色板、至少一个 image descriptor、完整 data sub-block、trailer，
  不只是看文件头。
- 页面上传 UI 使用 `XMLHttpRequest` 的 `upload.onprogress` 显示 **0~100% 进度条**；
  多文件按总体进度，按钮禁用并显示 “Uploading...”；上传到 100% 后服务端写入/校验期间
  显示 “Processing...”；完成后显示 “Upload complete: N file(s). ...”，失败时显示
  “Upload finished: x OK, y failed.” 并标红。C 的 `snprintf` 页面格式串里字面 `%` 要写成 `%%`。
- 上传流程（原子替换）：写 `upload.tmp` → flush/fsync → 结构校验 → 把目录里旧 GIF
  改名为隐藏的 `.backup.gif` → 删除目录内其他 `*.gif` → 重命名 `upload.tmp` 为
  `animation.gif` → 删除备份 → `ui_gifs_reload()`。任一步失败都会恢复旧文件，
  不会出现“上传失败后槽位空白”。写文件前调用 `ui_gifs_suspend()` 关闭正在播放的句柄。
- 建议尺寸：吉祥物 132x132，全屏 240~360 px；文件越小播放越流畅。

### OTA 固件更新

- 分区：`otadata` 0xf000/8KB；`ota_0` 0x20000/7MB；`ota_1` 0x720000/7MB。
- 配置页底部 “Firmware Update” 上传 `build/ds-balance.bin`（≤7MB），`POST /ota`。
  设备先校验首字节 `0xE9`，再流式写入非活动分区；`esp_ota_end()` 校验镜像，
  并比较 app description 的 `project_name` 与运行固件一致，然后切换启动分区并重启。
  镜像失败不会改变启动分区，4 秒后自动重启回原固件。
- `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y`：新镜像首次启动处于 PENDING_VERIFY，
  `app_main` 在所有核心初始化完成后调用 `esp_ota_mark_app_valid_cancel_rollback()`；
  若在此之前复位/崩溃，bootloader 回滚到上一个可用槽位。
- 页面顶部显示固件版本/编译时间（`PROJECT_VER=1.1.0`），可用于确认 OTA 是否生效。
- 实测（2.4GHz，RSSI 约 -66）：1.63MB 镜像，默认 5.7KB TCP 窗口约 118s；
  `CONFIG_LWIP_TCP_WND_DEFAULT`/`SND_BUF_DEFAULT=32768` + OTA 接收块 16KB +
  传输期间 `WIFI_PS_NONE` 后约 70s。链路抖动超过 15s 无数据会中止（3 次 5s 超时），
  HTTP 返回 500，4 秒后重启回原分区。
- 坏镜像/非 ESP 镜像：首字节不是 `0xE9` 或 `esp_ota_end()` 校验失败 → HTTP 500，
  启动分区不变；实测上传文本文件返回 500，重启后仍运行原分区。
- **修改分区表后必须用 USB 完整烧录一次**（`idf.py -p COM5 flash`），
  会自动写入 bootloader、partition table、`ota_data_initial.bin` 和 ota_0；
  NVS 在 0x9000 不受影响，Wi-Fi/API Key 保留。网页 OTA 只更新 app，不能修改分区表。
- 更新过程会关闭当前 GIF/界面并显示 “Firmware Update” 全屏进度页；期间余额任务暂停。
- 注意：`/ota` 与配置页一样没有认证，仅应在可信局域网使用。

### 网络 / 数据

- Wi-Fi 凭据只存在自己的 NVS 命名空间 `dsk`，Wi-Fi 驱动 `WIFI_STORAGE_RAM`。
- 配网热点名 `DeepSeek-<MAC 后两字节>`，无密码。
- 余额 API：`GET https://api.deepseek.com/user/balance`，`Authorization: Bearer <key>`，
  解析 `balance_infos[0].currency / total_balance`。
- TLS 使用内置固定 CA（`deepseek_ca.pem`），不依赖证书 bundle。
- 时钟不合法时先显示 “Syncing time...”，NTP 同步后再请求 HTTPS。

### NVS

命名空间 `dsk`：`ssid`、`pass`、`key`（API Key）。恢复出厂 = `nvs_erase_all` 该命名空间。

---

## 6. 已踩过的坑（重要）

1. **触摸/屏幕复位在 TCA9554 上，不是 GPIO。**
   - EXIO1 = 触摸复位，EXIO2 = LCD 复位；`i2c_exio_init()` 现在把输出寄存器初始化为
     `0xFF`（高），再在 display/touch 初始化时显式拉低/释放复位。
   - 读 ST77916 面板 ID 前必须先释放 EXIO2 复位，否则读回全 0，会选错初始化序列。
   - 正确顺序：I2C0 + EXIO 初始化 → EXIO2 释放复位 → 3 MHz 读寄存器 0x04 →
     80 MHz 建 IO → panel init。
2. **面板有两个变体。** 本板读回 `00 02 7F 7F` → 变体 2 → 使用
   `st77916_vendor_init.h` 的 `vendor_specific_init_new`；`00 7F 7F 7F` 用驱动默认序列。
3. **TF 卡 DAT3 由 TCA9554 IO3 控制（原理图网络名 SD_CS）。**
   - IO3 必须为高，SD 卡才能进入 SD 模式；`i2c_exio_init()` 输出 0xFF 并 `sdcard_init()`
     再补一个低-高脉冲。
   - 原理图 GPIO 表：IO14=SD_SCLK、IO16=SD_MISO(D0)、IO17=SD_MOSI(CMD)、
     Extend IO3=SD_CS；Extend IO4 是 IMU INT2（Arduino demo 的 `SD_D3_EN` 实际拨的是
     IO4，与 SD 无关，不要照抄）。
   - 第一张测试卡一直 `ACMD41 timeout (0x107)`；换 32GB SDHC 卡后 20 MHz 正常挂载。
     若再次遇到 0x107，先换卡/重插，并检查 IO3 是否为高。
4. **FATFS 必须启用长文件名。** `CONFIG_FATFS_LFN_HEAP=y` + `CONFIG_FATFS_MAX_LFN=255`。
   否则 `decrease-big`/`increase-big` 目录无法创建/打开（“cannot open”），
   用户自定义的长文件名 GIF 也读不到。
5. **LVGL GIF/文件系统配置。** `CONFIG_LV_USE_GIF=y`、`CONFIG_LV_USE_FS_STDIO=y`、
   `CONFIG_LV_FS_STDIO_LETTER=83`（'S'）、`CONFIG_LV_FS_STDIO_PATH="/sdcard"`、
   `CONFIG_LV_GIF_MAX_WIDTH/HEIGHT=1024`。GIF 路径形如 `S:/normal/animation.gif`。
6. **关闭 GIF 源前必须暂停定时器。** `lv_gif_set_src(gif, NULL)` 会先 resume 定时器再
   关闭解码器；不 `lv_gif_pause()` 的话下一帧回调会对已关闭的 GIF 调 `GIF_playFrame()`，
   表现为 `Guru Meditation ... InstrFetchProhibited`, PC=0。
7. **不要在 `LV_EVENT_READY` 里换源/释放 buffer。** 用 30 ms 一次性 timer 做下一阶段。
8. **余额刷新会打断场景。** 余额任务在场景期间跳过刷新（含 HTTPS 请求返回后的再次检查），
   否则旧逻辑的 `ui_balance_set_gif(NORMAL)` 会取消大图/小图。
9. **500x500 GIF 太慢。** 一律用 `resource/optimized/` 的 132/360 版本上传；
   实测大图一轮约 5.9 s、小图约 1.3 s（500x500 原始版约 11 s / 24 s）。
   编译优化必须保持 `CONFIG_COMPILER_OPTIMIZATION_PERF=y`（-O2），对 GIF 解码有明显帮助。
10. **Captive Portal DNS 任务栈溢出（已修复）。** 4096 字节栈 + 512/640 包缓冲 static。
11. **控制台必须走 USB-Serial/JTAG。** `CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG=y`。
12. **LVGL 配置必须用 CLIB 分配器**（`CONFIG_LV_USE_CLIB_MALLOC/STRING/SPRINTF`）。
13. **PSRAM + mbedTLS**：`CONFIG_SPIRAM=y`、`CONFIG_SPIRAM_MODE_OCT=y`、
    `CONFIG_MBEDTLS_DEFAULT_MEM_ALLOC=y`；GIF 的 ARGB8888 draw buffer（500x500 约 1 MB）
    和 mbedTLS 都依赖 PSRAM。`CONFIG_SPIRAM_USE_MALLOC=y` 必须保持。
14. **电源锁存**：启动早期必须把 GPIO7 拉高，否则松开电源键会掉电。长按 PWR 8 秒且
    电池电压 > 2.5V 时软件断电（仅电池场景）。
15. **屏幕是圆形显示区，不是方形。** 所有 UI 必须在内切圆安全区内：
    - 标题居中 `TOP_MID y=26`；时钟 `y=54`；电池居中 `y=76`；
      Wi-Fi 图标 `TOP_MID (95,50)`；金额行 `TOP_MID y=100`（font 48）；
      吉祥物 132x132 `TOP_MID y=158`；
    - 状态行 `BOTTOM_MID -44`（宽 240）；网址 `BOTTOM_MID -18`；
      刷新按钮 58px `RIGHT_MID (-20,20)`；设置页 Reset 180x42 `BOTTOM_MID -36`；
    - 不要使用全宽标题栏（圆形屏会裁掉左右两端）。
16. **`idf.py flash` 输出的 `--flash_mode dio` 正常**：镜像头 DIO，bootloader 启动后
    日志显示 `SPI Mode: QIO`，实际运行在 QIO。
17. **不要把 500x500 原图直接放小图槽位**；LVGL GIF 解码是 CPU 密集型，尺寸越大越慢。
    网页已提示推荐尺寸。
18. **余额未变化时不要重新加载 normal GIF。** 余额任务每 10 秒会在“余额未变”分支调用
    `ui_balance_set_gif(UI_GIF_NORMAL)`；若每次都关闭并重开文件，偶发的文件打开/解码失败
    会让吉祥物区域变空白。`ui.c` 现在用 `s_small_normal` 记录当前是否已在播放 normal，
    `s_scene == SCENE_IDLE && s_small_normal` 时直接返回；只有场景结束或加载失败后才重试。
19. **GIF 每帧都必须有局部色板（local color table）。** Pillow 生成的动画 GIF 往往第 0 帧
    使用全局色板、后续帧使用局部色板；AnimatedGIF/LVGL 在循环重启时解析这种混合结构会
    卡在第 0 帧并反复触发 `LV_EVENT_READY`（表现为吉祥物空白、`frame=0`）。
    `tools/make_sd_gifs.py` 现在会调用 `ensure_local_palettes()` 给缺少局部色板的帧补一份
    （复制全局色板），使每帧都有局部色板；`resource/optimized/*.gif` 已重新生成。
    另外 `lv_gif_set_loop_count()` 必须在 `lv_gif_set_src()` **之后**调用才有效，
    normal 的 `LV_EVENT_READY` 里也会再把循环次数设为 0。
20. **大图 GIF 已启用 AnimatedGIF Turbo + RGB565 优化，但需要维护组件补丁。**
    LVGL 9.6 的 `lv_gif` 默认不启用 Turbo，且 Turbo 解码器原来只支持 cooked 输出；
    本工程在 `managed_components` 里做了两处修改（`patches/lvgl_gif_turbo/`）：
    - `lv_gif.c`：给 `GIFIMAGE.pTurboBuffer` 分配/释放（`width*height + 24KB`，PSRAM）；
    - `gif.c`：在 `DecodeLZWTurbo()` 末尾增加 `GIF_DRAW_RAW` 的逐行回调（LVGL 需要）。
    `managed_components/` 不提交 Git；重新下载 LVGL 后必须运行
    `python tools/apply_gif_turbo_patch.py` 再编译，否则 Turbo 不生效（不会崩溃）。
    `tools/apply_gif_turbo_patch.py --check` 校验哈希和 LVGL 版本（9.6.0~1）；
    `main/CMakeLists.txt` 已把它挂到每次构建（`--warn` 模式，不阻断首次配置）。
    另外大图 GIF widget 使用 `LV_COLOR_FORMAT_RGB565`（省一半 draw buffer/写入），
    因此**全屏大图应是白底/不透明 GIF**；透明大图会显示黑底。
21. **LVGL 刷新周期已改为 16ms，SD 卡 40MHz 优先、20MHz 回退。** `CONFIG_LV_DEF_REFR_PERIOD=16`
    给 UI/时钟/加载动画 60Hz 上限（面板 60Hz）。`sdcard_init()` 先试 1-bit 40MHz，
    失败后自动用 20MHz 重试；运行中卡未挂载时每 60s 重试，网页上传前也会重试一次。
    若换卡后 20MHz 仍出现 CRC/挂载错误，再降低 `mount_card()` 的频率。
22. **OTA 分区表切换后必须完整重烧一次。** 旧固件是 8MB factory @0x10000；当前表
    `otadata` 位于 0xf000、`ota_0` 位于 0x20000、`ota_1` 位于 0x720000，两个槽各 7MB。
    每次修改分区表后必须用 USB 执行 `idf.py -p COM5 flash`，它会写入 bootloader、
    partition table、`ota_data_initial.bin` 和 ota_0；NVS 在 0x9000 不受影响，
    Wi-Fi/API Key 保留。不要只烧 app 而沿用旧分区表；网页 OTA 不能更新分区表。
    若首次启动异常，可先 `idf.py -p COM5 erase-flash`（会清 NVS）再烧。
23. **OTA 慢先看 TCP 窗口和 Wi-Fi，不要先怀疑 flash。** 默认 `LWIP_TCP_WND_DEFAULT=5760`
    在 2.4GHz/RTT 下把 1.63MB 上传限制到约 15KB/s（实测 118s）；改成 32768 后约 70s。
    OTA 接收块 16KB，传输期间 `esp_wifi_set_ps(WIFI_PS_NONE)`（失败恢复 MIN_MODEM）。
    连续 3 次（约 15s）收不到数据会主动中止并重启，避免旧代码那样把 Web 服务永久卡死。
    部分上传/校验失败不会改变启动分区；新镜像未在启动后确认会由 bootloader 回滚。

---

## 7. 当前验证状态（2026-12-02）

- `idf.py build` 成功；app 大小 `0x1975e0` ≈ 1.59 MiB；7 MB OTA 槽剩余约 77%。
- **2026-12-02 OTA 分区扩大**：`ota_0` 0x20000 起 7MB，`ota_1` 0x720000 起 7MB；
  `0xE20000~0xFFFFFF` 剩余 1.875MB 未分配。网页 `/ota` 上限同步改为 7MB。
  此变更必须 USB 完整烧录一次（网页 OTA 不能改分区表）。
- 新分区表已用 `idf.py -p COM5 flash` 烧录，esptool 校验通过；从 Flash 读回确认
  `ota_0`/`ota_1` 均为 `0x700000`（7168 KiB）。启动日志：
  `Loaded app from partition at offset 0x20000`、`running partition: ota_0`、
  `running firmware marked valid`；Wi-Fi 正常重连。
- 性能优化已落地：LVGL 刷新 16ms（UI 60Hz）、SD 40MHz 优先（失败回退 20MHz）、
  AnimatedGIF Turbo 补丁、大图 widget RGB565。实测大图一轮约 **4.5s**（原 5.9s）、
  小图约 **1.1s**、normal 约 30fps；大图剩余瓶颈仍是软件 GIF 解码/LVGL 图像绘制，
  Turbo 在该 GIF 上只有约 10~20% 增益。
- 卡上的 normal 当前是自定义 307KB GIF（不是 `resource/optimized/normal.gif` 的 449KB 版本）；
  如果它循环异常，重新上传 `resource/optimized/normal.gif`。大图/小图特殊槽位为优化版
  `animation.gif`，每帧都有局部色板。
- TF 卡：32GB SDHC；历史日志曾在 20 MHz 挂载；当前代码优先 40 MHz、失败自动回退 20 MHz。
  FATFS 长文件名 OK；5 个目录均找到 `animation.gif`。
- 正常 GIF：`S:/normal/animation.gif` 加载成功并循环播放（用户确认 SD 卡动画正常）。
  修复“余额未变时每 10 秒重开 normal GIF”后，日志只在进入界面时出现一次 normal GIF，
  后续余额轮询不再重载/中断动画。
- 已修复“中间动画空白”：优化版 GIF 第 0 帧缺局部色板导致 AnimatedGIF 循环重启失败；
  `tools/make_sd_gifs.py` 补齐后重新上传 normal/四张特殊 GIF。串口诊断确认 normal 的
  `frame` 在 0~31 持续变化（不再卡在 0）。
- 编译器 `CONFIG_COMPILER_OPTIMIZATION_PERF=y`（-O2）；GIF 解码比 -Og 快约 10~15%。
- 真实余额变化场景已验证：`CNY 36.40 → 36.37` 时：
  - 日志 `full-screen GIF: decrease-big` → 5.9 s 后
  - `small GIF: decrease` → 1.3 s 后
  - `special scene finished` → `normal GIF: S:/normal/animation.gif`
  - 金额更新、无崩溃、无 `Gif load failed`。
- 网页 GIF 上传已验证（AP 模式，PC 直连 `192.168.4.1`）：
  - 5 个槽位均返回 `200 {"result":"ok",...}`；
  - 上传后目录中只剩 `animation.gif`；
  - 非 GIF 文件返回 400，旧文件不被删除；
  - 页面含 “Animated GIFs (optional)” 区域和 5 个文件选择框 + JS 上传；
  - 用户已用手机在同一 Wi-Fi 下打开设备网页并看到/上传 GIF；
  - 页面上传已增加 XHR 进度条（0~100%）和完成/失败状态文字；页面新增 OTA 区域，
    `root_get_handler` 的静态页面缓冲区为 12 KB。
- 配置页已支持“已有 NVS 配置时留空保持原值”（SSID/密码/API Key 均不再强制）：
  - 页面显示 “Saved configuration found...”，输入框无 `required`；
  - 全空提交 → 200 “Configuration unchanged”，设备不断网、不重启；
  - SSID 预填 + 空密码/空 Key → unchanged（保留已保存密码，不会误改成开放网络）；
  - 只提交 API Key（SSID/密码留空）→ “Configuration saved”，保留 Wi-Fi，页面仍可达；
  - 首次配网仍要求缺少的 Wi-Fi/API 字段。
- 刷新按钮：按下缩放、点击图标旋转、屏幕中心 108px 圆形加载卡片；
  加载期间按钮禁用/半透明，用户确认连续点击只触发一次；请求结束后加载条自动消失。
- 网页配置 / Wi-Fi 连接 / NTP / TLS / 余额刷新 / 触摸刷新按钮 均已验证。

### 本次变更（2026-12-01，构建已验证，硬件待验证）

- GIF 上传改为**原子替换**：新文件结构校验通过、旧文件备份后才切换；失败自动恢复。
- OTA：`otadata` + `ota_0`/`ota_1` 各 7 MB（2026-12-02 由 4 MB 扩大）；网页 `/ota` 流式上传、镜像校验、
  `project_name` 校验、启动分区切换、rollback 确认；OTA 全屏进度页；固件版本 1.1.0。
- SD：40 MHz 挂载失败自动回退 20 MHz；运行中未挂载每 60 s 重试；网页上传前重试。
- 构建钩子：`tools/apply_gif_turbo_patch.py --check --warn` 每次构建检查哈希和 LVGL 版本。
- 构建结果：bootloader `0x57a0`；app `0x1975e0`；镜像头 DIO、运行 QIO 不变。
- **硬件已验证（2026-12-02）**：
  - 新分区表 USB 烧录成功，bootloader 从 `ota_0` (0x20000) 启动；app version 1.1.0；
    SD 卡实测以 **40 MHz** 挂载（未触发 20 MHz 回退）；TCA9554/屏幕/触摸/Wi-Fi/NTP/
    余额刷新正常；日志出现 `running firmware marked valid`。
  - 网页 OTA 成功：HTTP 200 → 写入 `ota_1` → 重启后 `running partition: ota_1` →
    `marked valid`；1.63MB 约 **70s**（优化前 118s）。
  - 非法固件：HTTP 500，启动分区不变，重启后仍运行原分区。
  - 部分上传：30% 处链路中断，3 次接收超时后中止，启动分区不变，重启后仍在 `ota_1`。
  - rollback：向 `ota_1` 写入“启动后、mark valid 前复位”的镜像并把 otadata 状态设为 NEW；
    重启后 `ota_1` 变为 **ABORTED**，设备回到 `ota_0` 并标记 **VALID**。
  - 非法 GIF 上传：HTTP 400，`normal` 目录原 71786 字节 GIF 保留，设备正常启动播放。
- 本机页面预览：完整页面 8180 字节（`root_get_handler` 缓冲 12288），浏览器控制台无错误，
  6 个文件输入（5 个 GIF + 1 个固件），两个 script 块均正常。
- **尚未验证**：SD 40MHz 失败后的 20MHz 回退路径（当前卡 40MHz 正常）；OTA 全屏
  “Firmware Update” 页面的视觉检查（日志确认已进入更新流程且无崩溃）。

> 当前设备 NVS 中保存着测试用 Wi-Fi/API Key（未记录在本文件中）。
> 清空方法：网页 Factory Reset、设置页 Reset 长按 3 秒、BOOT 长按 5 秒、
> `erase_region 0x9000 0x6000` 或 `idf.py -p COM5 erase-flash`。
>
> 2026-12-02 rollback 实测后：设备运行 `ota_0`，`ota_1` 也已写入正常 1.1.0 镜像；
> otadata 中 `ota_1` 状态仍为 ABORTED（测试遗留），不影响启动，下一次 OTA 会覆盖。

**已知环境问题（非代码）：**

- 2.4GHz Wi-Fi 偶发断连（reason 2/205/201），重连逻辑会自动恢复；
- 偶尔 `ESP_ERR_HTTP_CONNECT`/`no response headers`，下一次刷新恢复；
- 路由器可能开启客户端隔离：若 PC 访问设备 STA IP 超时，请用手机连同一 Wi-Fi，
  或让设备进入 AP 模式后用 PC 连 `DeepSeek-D515`。本机测试时 PC 可直接访问设备
  STA IP（当前测试为 `192.168.1.9`，DHCP 地址可能变化，以屏幕底部为准）。

**可选优化：**

1. 大图 GIF 一轮 4.5 秒仍偏慢；用户当前选择优先保持 360x360 清晰度。
   可把 `resource/optimized/*-big.gif` 改成 240x240 或减少帧数再上传（画质/流畅度取舍）。
2. AnimatedGIF Turbo 已启用但对该 360x360/32 帧素材只有约 10~20% 增益；剩余瓶颈是
   软件 GIF 解码与 LVGL 图像绘制。进一步优化需要自定义帧缓存播放器/预解码或更低分辨率。
3. `CONFIG_LV_GIF_CACHE_DECODE_DATA` 在 LVGL 9.6 源码中未实际使用，启用无意义。
4. 可把上传时的 GIF 在 PC 端预处理（`tools/make_sd_gifs.py`）后再上传。
5. 可读取 PCF85063A RTC 作为 NTP 前的时间源；QMI8658 手势/唤醒；低电量提示。
6. 需要在硬件上验证：SD 40MHz 失败后的 20MHz 回退路径（当前卡 40MHz 正常，回退未触发）；
   OTA 全屏 “Firmware Update” 页面的视觉检查（日志确认流程正常，未目视确认布局）。

---

## 8. 参考资源

- 参考工程（ESP32-S2，已验证）：`D:\espressif\project\deepseek-usage`
  - `README.md` 有 TLS/内存/踩坑记录，HTTPS 问题优先读。
  - 业务代码（wifi_mgr、webserver、config_store、balance、ntp_time、button）基本原样移植。
- 开发板官方资料：`D:\espressif\project\esp32-s3-touch-lcd-1.85`
  - `技术手册\`：ESP32-S3、CST816S、PCF85063A、QMI8658A、PCM5101 数据手册。
  - `硬件资料\ESP32-S3-Touch-LCD-1.85_V2.1.pdf`：原理图（TF 卡/EXIO3 关键）。
  - `示例程序\ESP32-S3-Touch-LCD-1.85-Demo\ESP-IDF\ESP32-S3-Touch-LCD-1.85-Test\`：
    官方驱动来源（LVGL 8.3，仅供参考，不要整体套用）。
- 原理图工程（LCEDA Pro，独立仓库）：
  <https://github.com/Celeron1996/JLCEDA_Waveshare-ESP32-S3-Touch-LCD-1.85>
  - 本地路径：`C:\Users\zhusl\Documents\LCEDA-Pro\projects\Waveshare-ESP32-S3-Touch-LCD-1.85-SCH`
  - 引脚确认与修正记录：`hardware/schematic/pin_map.md`

---

## 9. 常用排查命令

```powershell
# 激活环境后
idf.py size
idf.py partition-table
idf.py -p COM5 monitor          # 退出 Ctrl+]

# 查看串口
[System.IO.Ports.SerialPort]::GetPortNames()
Get-PnpDevice -Class Ports | Select-Object Status, FriendlyName

# 仅擦 NVS 进入配网模式（保留 app）
python -m esptool --chip esp32s3 -p COM5 -b 460800 --before default_reset --after hard_reset erase_region 0x9000 0x6000

# 上传 GIF（设备 AP 模式，PowerShell）
Invoke-WebRequest -Uri "http://192.168.4.1/upload?slot=normal" -Method Post -InFile "resource\optimized\normal.gif" -ContentType "image/gif" -UseBasicParsing

# 网页 OTA（设备 STA/AP 可达时；成功后约 1.5s 重启）
Invoke-WebRequest -Uri "http://192.168.4.1/ota" -Method Post -InFile "build\ds-balance.bin" -ContentType "application/octet-stream" -TimeoutSec 180 -UseBasicParsing

# 查看当前运行分区（启动日志）
# 复位后串口应出现：ota: running partition: ota_0 / ota_1

# 读取 otadata（seq/state/crc，state: 0=NEW 1=PENDING 2=VALID 3=INVALID 4=ABORTED）
python -m esptool --chip esp32s3 -p COM5 -b 460800 --before default_reset --after no_reset read_flash 0xf000 0x2000 otadata.bin
```
