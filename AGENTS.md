# AGENTS.md

## 项目概述
ESP8266 智能桌面时钟，仓库：https://github.com/Mars-Sea/esp8266-desk-display
硬件：SD2/小电视开发板（ESP-12S），ST7789 240x240 SPI TFT，引脚定义见 platformio.ini 的 build_flags。
功能：NTP 时钟、天气+3天预报（Open-Meteo）、油价（qiyoujiage HTML 抓取）、Kimi Code 用量，4 屏每 15 秒轮播，Web 管理后台，OTA 升级。

## 构建与烧录
- PlatformIO：`/Users/mars-sea/Documents/Default Project/.pio-venv/bin/pio run`（工作目录 my-firmware/）
- 编译后 extra_script.py 自动复制 firmware.bin 到 web-flash/
- 烧录：`cd web-flash && python3 -m http.server 8000`，页面支持 USB 烧录和 WiFi OTA 推送
- 设备端 OTA：POST 固件到 `http://<device-ip>/update`
- 改完代码必须 `pio run` 编译通过才算完成

## 目录结构
- `src/main.cpp` — 全部固件逻辑（单文件，含 Web 后台）
- `include/config.h` — 公开默认配置（WiFi 必须为空）
- `include/config.local.h` — 本地 WiFi 凭证（gitignored，禁止提交）
- `platformio.ini` — nodemcuv2 + LittleFS，TFT_eSPI 引脚在 build_flags
- `web-flash/` — 浏览器烧录页（esp-web-tools + 自研 OTA 推送）

## 硬性约束
1. **屏幕只用 ASCII 字符**：中文字库（U8g2 wqy）会触发 Exception 3 崩溃，禁止引入；网页端可以用中文
2. **禁止提交**：`include/config.local.h`、`web-flash/firmware.bin`（二进制内嵌 WiFi 密码）、`.pio/`
3. **网络请求必须节流**：天气 10min、油价 12h、Kimi 5min，失败后按各自 retry 间隔，避免被封
4. **内存有限**（空闲堆约 40KB）：HTTP 响应要有大小上限；油价抓取用 9KB 有界流式读取，禁止整页下载
5. HTTPS 用 `WiFiClientSecure` + `setInsecure()`；油价 www 站只能用 HTTP 明文（HTTPS 被拦）

## 架构要点
- 状态机：`ST_PORTAL / ST_INFO / ST_CLOCK / ST_OIL / ST_FORECAST / ST_KIMI`，loop() 中 15s 轮播
- 设置持久化：LittleFS 文本文件（/wifi.txt、/theme.txt 等），`loadSettings()` 在 setup() 开头调用
- 定时任务模式：`lastAttemptMs == 0` 时立即首次执行，之后按间隔；新增任务照此模式
- 屏幕刷新：用 `prev*` 缓存对比，只重绘变化区域，避免整屏闪烁
- 夜间调光：`applyBrightness()` 每秒检查，仅目标值变化时写 PWM（TFT_BL 低电平有效）
- WiFi 优先级：LittleFS 保存 > config.local.h 编译内置 > 15s 超时开 `MyClock-Setup` 热点

## 调试验证
- 串口 115200，日志前缀：`[boot] [wifi] [ntp] [wthr] [oil] [kimi]`
- 免串口日志：浏览器访问 `http://<device-ip>/logs`（环形缓冲最近 32 条，页面每 3 秒自动刷新；`/logs.txt` 返回纯文本）
- 新增日志统一用 `logf()`（同时写串口 + 环形缓冲），不要直接调 `Serial.print*`
- 当前资源占用约 RAM 59% / Flash 59%，新增功能注意余量
