<div align="center">

# 🖥️ ESP8266 Desk Display

**基于 ESP8266 + ST7789 的智能桌面信息屏**

时钟 · 天气 · 空气质量 · 三日预报 · 油价 · Kimi 用量 —— 四屏轮播，一瞥尽览

[![Platform](https://img.shields.io/badge/Platform-ESP8266-blue?logo=espressif)](https://www.espressif.com/)
[![Framework](https://img.shields.io/badge/Framework-Arduino-00979D?logo=arduino)](https://www.arduino.cc/)
[![Display](https://img.shields.io/badge/Display-ST7789%20240x240-orange)](https://github.com/Mars-Sea/esp8266-desk-display)
[![Build](https://img.shields.io/badge/Build-PlatformIO-f28a1a?logo=platformio)](https://platformio.org/)
[![License](https://img.shields.io/badge/License-MIT-green)](LICENSE)

</div>

---

## ✨ 功能特性

| 功能 | 说明 |
|------|------|
| 🕐 **NTP 时钟** | 大号 `HH:MM:SS` 单行时间，自动对时，秒级刷新无闪烁 |
| 🌤️ **实时天气** | Open-Meteo 免费接口，温度 / 湿度 / 风速 / 天气图标 |
| 😷 **空气质量** | US AQI 指数，绿→红六级颜色分级，一眼看出空气好坏 |
| 📅 **三日预报** | 未来三天日期、星期、天气图标、温度区间 |
| ⛽ **油价查询** | 92 / 95 / 98 / 0号柴油 + 下次调价时间，城市可配置 |
| 🤖 **Kimi Code 用量** | 5 小时窗口 + 周配额双进度条，余量颜色预警 |
| 🎨 **四种主题** | 经典黑 / 深蓝夜 / 森林绿 / 暖橙，整套配色联动 |
| 🌙 **夜间调光** | 按时间段自动降亮度（默认 23:00–07:00 → 10%） |
| 🌐 **Web 后台** | WiFi、城市、亮度、主题、Token 全部网页配置 |
| 📡 **OTA 升级** | 浏览器上传固件，带实时进度条，告别数据线 |

---

## 📺 屏幕预览

四屏每 15 秒自动轮播，右下角显示页码。

**① 时钟屏** — 时间 + 日期 + 天气卡片

```
┌────────────────────────────┐
│ MY CLOCK        192.168.x.x│
│                            │
│         18:56:30           │
│       2026-07-31           │
│  ╭──────────────────────╮  │
│  │ ☀  Shanghai          │  │
│  │    28 C      CLEAR   │  │
│  │             AQI 45 ● │  │
│  │    HUM 88%  WIND 4   │  │
│  ╰──────────────────────╯  │
│ WIFI                v0.3.0 │
└────────────────────────────┘
```

**② 油价屏** — 四种油价 + 调价时间

```
┌────────────────────────────┐
│ FUEL PRICE   sichuan/chengdu
│  ╭──────────────────────╮  │
│  │ FUEL TYPE  PRICE CNY │  │
│  │ 92            7.52   │  │
│  │ 95            8.03   │  │
│  │ 98            9.17   │  │
│  │ DIESEL        7.13   │  │
│  ╰──────────────────────╯  │
│ NEXT UPDATE  07/17 24:00   │
│ qiyoujiage.com       2 / 4 │
└────────────────────────────┘
```

**③ 预报屏** — 未来三天

```
┌────────────────────────────┐
│ FORECAST          Shanghai │
│  ╭──────────────────────╮  │
│  │ 08/01  ☀   25 ~ 33C │  │
│  │ SAT                  │  │
│  │ 08/02  🌧   24 ~ 30C │  │
│  │ SUN                  │  │
│  │ 08/03  ⛅   26 ~ 34C │  │
│  │ MON                  │  │
│  ╰──────────────────────╯  │
│ open-meteo.com       3 / 4 │
└────────────────────────────┘
```

**④ Kimi 用量屏** — 双配额进度条

```
┌────────────────────────────┐
│ KIMI USAGE    INTERMEDIATE │
│  ╭──────────────────────╮  │
│  │ 5-HOUR WINDOW    93% │  │
│  │ 93 / 100 LEFT        │  │
│  │ ████████████████░░░░ │  │
│  │ RESET 08/01 19:59    │  │
│  ╰──────────────────────╯  │
│  ╭──────────────────────╮  │
│  │ WEEKLY QUOTA     99% │  │
│  │ 99 / 100 LEFT        │  │
│  │ █████████████████░░░ │  │
│  │ RESET 08/03 12:59    │  │
│  ╰──────────────────────╯  │
│ api.kimi.com         4 / 4 │
└────────────────────────────┘
```

---

## 🔧 硬件需求

**SD2 / 小电视开发板**（ESP-12S + 1.54" ST7789 240×240 SPI TFT），引脚已在固件中固化：

| TFT 引脚 | GPIO | 备注 |
|----------|------|------|
| MOSI | GPIO13 (D7) | 硬件 SPI |
| SCLK | GPIO14 (D5) | 硬件 SPI |
| CS | GPIO15 (D8) | |
| DC | GPIO0 (D3) | |
| RST | GPIO2 (D4) | |
| BL | GPIO5 (D1) | 背光，低电平有效，PWM 调光 |

引脚不同的板子，修改 `platformio.ini` 里的 `build_flags` 即可。

---

## 🚀 快速开始

### 1. 准备环境

安装 [PlatformIO](https://platformio.org/)（VS Code 插件或命令行均可）。

### 2. 编译

```bash
pio run
```

编译完成后 `firmware.bin` 会自动复制到 `web-flash/` 目录。

### 3. 烧录（二选一）

**方式 A：网页 USB 烧录（推荐，无需装任何驱动工具）**

```bash
cd web-flash && python3 -m http.server 8000
```

打开 `http://localhost:8000`，USB 连接板子，点「⚡ 连接设备并烧录」（需 Chrome / Edge）。

**方式 B：命令行烧录**

```bash
pio run -t upload
```

### 4. 配网

首次开机（或未配置 WiFi 时）会自动开启热点：

1. 手机连接 `MyClock-Setup`
2. 浏览器打开 `192.168.4.1`，选择家里 WiFi 并输入密码
3. 设备联网后屏幕显示 IP，浏览器打开即可进入管理后台

> 💡 也可以在 `include/config.local.h` 中写入 WiFi 凭证编译进固件（该文件已被 gitignore，不会泄露）。

---

## 🌐 网页后台

浏览器访问 `http://<设备IP>/`，可以：

- 📶 查看 WiFi 信号、IP、运行时间、剩余内存
- ✏️ 修改 WiFi / 天气城市 / 油价地区 / Kimi Token
- 🔆 拖动滑块调节亮度（0–100%）
- 🎨 切换四种时钟主题
- 🌙 配置夜间调光时段与亮度
- 📡 跳转 OTA 升级页（带实时进度条）
- ♻️ 重启 / 重置 WiFi

所有配置保存在 LittleFS，断电不丢失。

---

## 📡 OTA 无线升级

设备运行 v0.3.0+ 后，升级再也不用插线：

1. 本地修改代码，`pio run` 编译
2. 打开 `http://<设备IP>/update`，选择 `.pio/build/nodemcuv2/firmware.bin`
3. 进度条走完后设备自动重启，约 1 分钟

web-flash 页面也内置了 WiFi 推送功能：输入设备 IP，一键把最新固件推过去。

---

## ⚙️ 配置项一览

| 配置项 | 默认值 | 说明 |
|--------|--------|------|
| 天气城市 | `Shanghai` | 英文或拼音，Open-Meteo 地理编码 |
| 油价地区 | `sichuan/chengdu` | qiyoujiage.com 的路径格式 |
| Kimi Token | 空 | api.kimi.com 的 `sk-` Key，用于用量查询 |
| 屏幕亮度 | `100` | 0–100，PWM 调光 |
| 时钟主题 | `经典黑` | 共 4 套配色 |
| 夜间调光 | 开 | 默认 23:00–07:00，亮度 10% |

---

## 🔌 数据来源

| 数据 | 来源 | 说明 |
|------|------|------|
| 天气 / 预报 / AQI | [Open-Meteo](https://open-meteo.com/) | 免费、无需 Key |
| 油价 | [汽油价格网](https://www.qiyoujiage.com/) | 网页抓取，每 12 小时一次 |
| Kimi 用量 | [api.kimi.com](https://api.kimi.com/) | 需要 API Key，每 5 分钟一次 |
| 时间 | pool.ntp.org | UTC+8 |

所有请求都做了节流与失败退避，不会对数据源造成压力。

---

## 📁 项目结构

```
├── include/
│   ├── config.h            # 公开默认配置
│   └── config.local.h      # 本地凭证（gitignored，自行创建）
├── src/
│   └── main.cpp            # 全部固件逻辑
├── web-flash/
│   ├── index.html          # 浏览器烧录页（USB + WiFi 推送）
│   └── manifest.json       # esp-web-tools 配置
├── platformio.ini          # 板型 / 引脚 / 依赖
├── extra_script.py         # 编译后自动复制固件
└── AGENTS.md               # AI 助手项目约定
```

依赖库：`TFT_eSPI`、`WiFiManager`、`ArduinoJson 7`、`ESP8266HTTPUpdateServer`

---

## ❓ 常见问题

<details>
<summary><b>为什么屏幕上不显示中文？</b></summary>

ESP8266 内存有限，完整中文字库（U8g2 wqy）初始化时会触发 Exception 3 崩溃。因此屏幕统一使用 ASCII 显示（湿度 = HUM、风速 = WIND），Web 后台不受此限制，可正常显示中文。
</details>

<details>
<summary><b>油价一直获取失败？</b></summary>

- 确认后台「油价地区路径」格式正确，如 `sichuan/chengdu`，不要带 `.shtml`
- 网页版路径可在 qiyoujiage.com 打开对应城市页面，从地址栏复制
- 抓取有 12 小时间隔，串口日志 `[oil]` 可查看具体原因
</details>

<details>
<summary><b>Kimi 屏显示 SET TOKEN？</b></summary>

在网页后台填入 `sk-` 开头的 Kimi Code API Key，保存重启即可。Token 仅存储在设备本地 flash，管理页只显示前 6 位。
</details>

<details>
<summary><b>OTA 上传失败 / 页面卡住？</b></summary>

v0.3.0+ 的升级页带实时进度条。上传期间请勿断电或刷新页面，写入 Flash 约需 1 分钟，完成后自动重启。升级失败不会变砖，重刷即可。
</details>

---

## 📄 License

MIT License — 随意使用、修改、分发。

---

<div align="center">

如果这个项目对你有帮助，欢迎 ⭐ Star

</div>
