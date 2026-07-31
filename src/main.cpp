#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <ESP8266HTTPClient.h>
#include <ESP8266HTTPUpdateServer.h>
#include <WiFiClientSecure.h>
#include <WiFiClient.h>
#include <ArduinoJson.h>
#include <WiFiManager.h>
#include <TFT_eSPI.h>
#include <LittleFS.h>
#include <time.h>

#include "config.h"

TFT_eSPI tft = TFT_eSPI();
WiFiManager wifiManager;
ESP8266WebServer webServer(80);
ESP8266HTTPUpdateServer httpUpdater;

// ---- Remote log ring buffer (viewable at /logs) ----
#define LOG_LINES 32
#define LOG_LINE_LEN 112

char logRing[LOG_LINES][LOG_LINE_LEN];
int logHead = 0;   // next write slot
int logCount = 0;  // valid entries

void logf(const char *fmt, ...) {
  char line[LOG_LINE_LEN];
  va_list args;
  va_start(args, fmt);
  vsnprintf(line, sizeof(line), fmt, args);
  va_end(args);
  size_t len = strlen(line);
  while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) line[--len] = 0;
  Serial.println(line);
  snprintf(logRing[logHead], LOG_LINE_LEN, "[%8lu] %s", millis() / 1000UL, line);
  logHead = (logHead + 1) % LOG_LINES;
  if (logCount < LOG_LINES) logCount++;
}

int brightness = BRIGHTNESS_DEFAULT;
bool defaultWifiAttempt = false;
bool wifiPortalStarted = false;
unsigned long defaultWifiDeadlineMs = 0;
String savedWifiSsid;
String savedWifiPassword;
String weatherCity = DEFAULT_WEATHER_CITY;
String oilPath = DEFAULT_OIL_PATH;
String kimiToken;
int theme = DEFAULT_THEME;
bool ntpSynced = false;
bool nightDimEnabled = NIGHT_DIM_DEFAULT;
int nightStartHour = NIGHT_START_HOUR;
int nightEndHour = NIGHT_END_HOUR;
int nightBrightness = NIGHT_BRIGHTNESS;

const char *WIFI_SETTINGS_FILE = "/wifi.txt";
const char *WEATHER_CITY_FILE = "/weather_city.txt";
const char *OIL_PATH_FILE = "/oil_path.txt";
const char *KIMI_TOKEN_FILE = "/kimi_token.txt";
const char *BRIGHTNESS_FILE = "/brightness.txt";
const char *THEME_FILE = "/theme.txt";
const char *NIGHT_FILE = "/night.txt";

int appliedBrightness = -1;

void setBacklight(int percent) {
  percent = constrain(percent, 0, 100);
  if (percent == appliedBrightness) return;
  appliedBrightness = percent;
  analogWrite(TFT_BL, 100 - percent);
}

void applyBrightness() {
  int target = brightness;
  if (nightDimEnabled && ntpSynced) {
    time_t now;
    time(&now);
    struct tm *ti = localtime(&now);
    int hh = ti->tm_hour;
    bool night = nightStartHour <= nightEndHour
                     ? (hh >= nightStartHour && hh < nightEndHour)
                     : (hh >= nightStartHour || hh < nightEndHour);
    if (night) target = nightBrightness;
  }
  setBacklight(target);
}

String readFile(const char *path, const String &fallback) {
  if (!LittleFS.exists(path)) return fallback;
  File f = LittleFS.open(path, "r");
  if (!f) return fallback;
  String value = f.readString();
  f.close();
  value.trim();
  return value.length() ? value : fallback;
}

void writeFile(const char *path, const String &value) {
  File f = LittleFS.open(path, "w");
  if (!f) return;
  f.print(value);
  f.close();
}

void loadSettings() {
  if (!LittleFS.begin()) {
    logf("[fs] LittleFS mount failed");
    return;
  }
  String wifi = readFile(WIFI_SETTINGS_FILE, "");
  int split = wifi.indexOf('\n');
  if (split >= 0) {
    savedWifiSsid = wifi.substring(0, split);
    savedWifiPassword = wifi.substring(split + 1);
    savedWifiSsid.trim();
    savedWifiPassword.trim();
  }
  weatherCity = readFile(WEATHER_CITY_FILE, DEFAULT_WEATHER_CITY);
  oilPath = readFile(OIL_PATH_FILE, DEFAULT_OIL_PATH);
  kimiToken = readFile(KIMI_TOKEN_FILE, "");
  brightness = constrain(readFile(BRIGHTNESS_FILE, String(BRIGHTNESS_DEFAULT)).toInt(), 0, 100);
  theme = constrain(readFile(THEME_FILE, String(DEFAULT_THEME)).toInt(), 0, 3);
  String night = readFile(NIGHT_FILE, String(NIGHT_DIM_DEFAULT) + "," + String(NIGHT_START_HOUR) + "," +
                                      String(NIGHT_END_HOUR) + "," + String(NIGHT_BRIGHTNESS));
  int p1 = night.indexOf(','), p2 = night.indexOf(',', p1 + 1), p3 = night.indexOf(',', p2 + 1);
  if (p1 > 0 && p2 > p1 && p3 > p2) {
    nightDimEnabled = night.substring(0, p1).toInt() != 0;
    nightStartHour = constrain(night.substring(p1 + 1, p2).toInt(), 0, 23);
    nightEndHour = constrain(night.substring(p2 + 1, p3).toInt(), 0, 23);
    nightBrightness = constrain(night.substring(p3 + 1).toInt(), 0, 100);
  }
}

void configModeCallback(WiFiManager *wm) {
  tft.fillScreen(TFT_BLACK);
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.drawString("WiFi setup needed", 8, 32, 2);
  tft.drawString("Connect phone to AP:", 8, 62, 2);
  tft.setTextColor(TFT_YELLOW, TFT_BLACK);
  tft.drawString(WIFI_PORTAL_AP_NAME, 8, 87, 2);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.drawString("then open 192.168.4.1", 8, 117, 2);
  tft.setTextColor(TFT_DARKGREY, TFT_BLACK);
  tft.drawString("Firmware v" FW_VERSION, 8, 215, 2);
}

void startConfigPortal() {
  if (wifiPortalStarted) return;
  wifiPortalStarted = true;
  logf("[wifi] starting configuration portal...");
  wifiManager.autoConnect(WIFI_PORTAL_AP_NAME);
}

void setupWiFi() {
  wifiManager.setAPCallback(configModeCallback);
  wifiManager.setConfigPortalBlocking(false);
  tft.fillScreen(TFT_BLACK);
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.drawString("Connecting WiFi...", 8, 100, 2);
  if (savedWifiSsid.length() > 0) {
    WiFi.mode(WIFI_STA);
    WiFi.begin(savedWifiSsid.c_str(), savedWifiPassword.c_str());
    defaultWifiAttempt = true;
    defaultWifiDeadlineMs = millis() + DEFAULT_WIFI_TIMEOUT_MS;
    logf("[wifi] trying saved WiFi: %s\n", savedWifiSsid.c_str());
  } else if (strlen(DEFAULT_WIFI_SSID) > 0) {
    WiFi.mode(WIFI_STA);
    WiFi.begin(DEFAULT_WIFI_SSID, DEFAULT_WIFI_PASSWORD);
    logf("[wifi] trying compiled WiFi: %s\n", DEFAULT_WIFI_SSID);
    tft.fillScreen(TFT_BLACK);
    tft.setTextDatum(TL_DATUM);
    tft.setTextColor(TFT_WHITE, TFT_BLACK);
    tft.drawString("Connecting WiFi...", 8, 90, 2);
    tft.setTextColor(TFT_YELLOW, TFT_BLACK);
    tft.drawString(DEFAULT_WIFI_SSID, 8, 120, 2);
    defaultWifiAttempt = true;
    defaultWifiDeadlineMs = millis() + DEFAULT_WIFI_TIMEOUT_MS;
  } else {
    startConfigPortal();
  }
}

// ---- Web management page ----
bool webServerStarted = false;

String htmlEscape(const String &s) {
  String out;
  out.reserve(s.length());
  for (unsigned int i = 0; i < s.length(); i++) {
    char c = s.charAt(i);
    if (c == '&') out += "&amp;";
    else if (c == '<') out += "&lt;";
    else if (c == '>') out += "&gt;";
    else if (c == '"') out += "&quot;";
    else out += c;
  }
  return out;
}

String uptimeText() {
  unsigned long ms = millis();
  int d = ms / 86400000UL;
  int h = (ms % 86400000UL) / 3600000UL;
  int m = (ms % 3600000UL) / 60000UL;
  int s = (ms % 60000UL) / 1000UL;
  char buf[32];
  if (d > 0) snprintf(buf, sizeof(buf), "%dd %02d:%02d:%02d", d, h, m, s);
  else snprintf(buf, sizeof(buf), "%02d:%02d:%02d", h, m, s);
  return String(buf);
}

void handleRoot() {
  String html;
  html.reserve(4096);
  html += "<!DOCTYPE html><html><head><meta charset='utf-8'><meta name='viewport' "
          "content='width=device-width,initial-scale=1'><title>My Device</title>";
  html += "<style>body{font-family:-apple-system,sans-serif;max-width:480px;margin:24px "
          "auto;padding:0 16px;color:#222} h1{font-size:22px;margin-bottom:4px} "
          "table{width:100%;border-collapse:collapse;margin-top:16px} "
          "td{padding:8px 6px;border-bottom:1px solid #eee;font-size:14px} "
          "td:first-child{color:#666;width:40%} .val{font-weight:600} "
          ".btn{display:block;width:100%;box-sizing:border-box;padding:12px;margin-top:12px;"
          "border:none;border-radius:8px;font-size:15px;font-weight:600;text-align:center;"
          "color:#fff;cursor:pointer} .btn-primary{background:#2563eb} .btn-danger{background:#dc2626} "
          ".section{margin-top:24px;border-top:1px solid #eee;padding-top:16px} "
          "label{display:block;margin-top:12px;font-size:14px;font-weight:600}"
          "input,select{width:100%;box-sizing:border-box;padding:10px;margin-top:4px;font-size:16px}"
          ".btn-primary{background:#2563eb}</style>"
          "</head><body>";
  html += "<h1>My ESP8266</h1>";
  html += "<p style='color:#888;margin:0 0 8px;font-size:13px'>v" FW_VERSION "</p>";
  html += "<table>";
  html += "<tr><td>WiFi</td><td class='val'>" + htmlEscape(WiFi.SSID()) + "</td></tr>";
  html += "<tr><td>IP</td><td class='val'>" + WiFi.localIP().toString() + "</td></tr>";
  html += "<tr><td>RSSI</td><td class='val'>" + String(WiFi.RSSI()) + " dBm</td></tr>";
  html += "<tr><td>Uptime</td><td class='val'>" + uptimeText() + "</td></tr>";
  html += "<tr><td>Free Heap</td><td class='val'>" + String(ESP.getFreeHeap()) + " B</td></tr>";
  html += "<tr><td>天气城市</td><td class='val'>" + htmlEscape(weatherCity) + "</td></tr>";
  html += "<tr><td>油价地区</td><td class='val'>" + htmlEscape(oilPath) + "</td></tr>";
  html += "<tr><td>Kimi Token</td><td class='val'>" +
          String(kimiToken.length() ? htmlEscape(kimiToken.substring(0, 6)) + "..." : "未配置") + "</td></tr>";
  html += "<tr><td>时钟主题</td><td class='val'>主题 " + String(theme + 1) + "</td></tr>";
  html += "</table>";
  html += "<div class='section'><h2>显示设置</h2>";
  html += "<form method='POST' action='/settings'>";
  html += "<label>WiFi 名称</label><input name='ssid' value='" + htmlEscape(savedWifiSsid) + "'>";
  html += "<label>WiFi 密码</label><input name='password' type='password' value='" + htmlEscape(savedWifiPassword) + "'>";
  html += "<label>天气城市（英文或拼音）</label><input name='city' value='" + htmlEscape(weatherCity) + "' placeholder='Shanghai'>";
  html += "<label>油价地区路径</label><input name='oilpath' value='" + htmlEscape(oilPath) + "' placeholder='sichuan/chengdu'>";
  html += "<small>例如：sichuan/chengdu、guangdong/guangzhou，不要填写 .shtml</small>";
  html += "<label>Kimi Code Token</label><input name='kimitoken' type='password' value='" + htmlEscape(kimiToken) + "' placeholder='sk-...'>";
  html += "<small>用于查询 Kimi Code 用量，api.kimi.com 的 API Key</small>";
  html += "<label>屏幕亮度：<span id='bv'>" + String(brightness) + "%</span></label>";
  html += "<input name='brightness' type='range' min='0' max='100' value='" + String(brightness) + "' oninput=\"bv.textContent=this.value+'%'\">";
  html += "<label>时钟主题</label><select name='theme'>";
  html += "<option value='0'" + String(theme == 0 ? " selected" : "") + ">经典黑</option>";
  html += "<option value='1'" + String(theme == 1 ? " selected" : "") + ">深蓝夜</option>";
  html += "<option value='2'" + String(theme == 2 ? " selected" : "") + ">森林绿</option>";
  html += "<option value='3'" + String(theme == 3 ? " selected" : "") + ">暖橙</option></select>";
  html += "<label><input type='checkbox' name='nightdim' value='1' style='width:auto;margin-right:6px'" +
          String(nightDimEnabled ? " checked" : "") + ">夜间自动调光</label>";
  html += "<label>夜间开始小时（0-23）</label><input name='nstart' type='number' min='0' max='23' value='" + String(nightStartHour) + "'>";
  html += "<label>夜间结束小时（0-23）</label><input name='nend' type='number' min='0' max='23' value='" + String(nightEndHour) + "'>";
  html += "<label>夜间亮度（0-100）</label><input name='nbright' type='number' min='0' max='100' value='" + String(nightBrightness) + "'>";
  html += "<button class='btn btn-primary'>保存设置并重启</button></form></div>";
  html += "<div class='section'><h2>固件升级</h2>";
  html += "<a class='btn btn-primary' href='/update' style='text-decoration:none'>OTA 升级页面</a>";
  html += "<p style='font-size:12px;color:#888'>选择 firmware.bin 上传，设备自动写入并重启。</p></div>";
  html += "<div class='section'><h2>运行日志</h2>";
  html += "<a class='btn btn-primary' href='/logs' style='text-decoration:none'>查看系统日志</a>";
  html += "<p style='font-size:12px;color:#888'>免串口查看运行日志（最近 32 条），页面每 3 秒自动刷新。</p></div>";
  html += "<div class='section'>";
  html += "<form method='POST' action='/restart' onsubmit=\"return confirm('Restart?');\">";
  html += "<button class='btn btn-danger'>Restart</button></form>";
  html += "<form method='POST' action='/reset-wifi' style='margin-top:8px' "
          "onsubmit=\"return confirm('Reset WiFi & restart?');\">";
  html += "<button class='btn btn-danger'>Reset WiFi</button></form>";
  html += "</div></body></html>";
  webServer.send(200, "text/html", html);
}

void handleSettings() {
  String ssid = webServer.arg("ssid");
  String password = webServer.arg("password");
  String city = webServer.arg("city");
  String newOilPath = webServer.arg("oilpath");
  String newKimiToken = webServer.arg("kimitoken");
  ssid.trim(); password.trim(); city.trim(); newOilPath.trim(); newKimiToken.trim();
  if (ssid.length()) {
    writeFile(WIFI_SETTINGS_FILE, ssid + "\n" + password);
    savedWifiSsid = ssid;
    savedWifiPassword = password;
  }
  if (city.length()) {
    weatherCity = city;
    writeFile(WEATHER_CITY_FILE, weatherCity);
  }
  if (newOilPath.length()) {
    newOilPath.replace("http://www.qiyoujiage.com/", "");
    newOilPath.replace("https://www.qiyoujiage.com/", "");
    newOilPath.replace("http://m.qiyoujiage.com/", "");
    newOilPath.replace("https://m.qiyoujiage.com/", "");
    if (newOilPath.startsWith("/")) newOilPath.remove(0, 1);
    if (newOilPath.endsWith(".shtml")) newOilPath.remove(newOilPath.length() - 6);
    oilPath = newOilPath;
    writeFile(OIL_PATH_FILE, oilPath);
  }
  if (newKimiToken.length()) {
    kimiToken = newKimiToken;
    writeFile(KIMI_TOKEN_FILE, kimiToken);
  }
  brightness = constrain(webServer.arg("brightness").toInt(), 0, 100);
  theme = constrain(webServer.arg("theme").toInt(), 0, 3);
  writeFile(BRIGHTNESS_FILE, String(brightness));
  writeFile(THEME_FILE, String(theme));
  nightDimEnabled = webServer.hasArg("nightdim");
  nightStartHour = constrain(webServer.arg("nstart").toInt(), 0, 23);
  nightEndHour = constrain(webServer.arg("nend").toInt(), 0, 23);
  nightBrightness = constrain(webServer.arg("nbright").toInt(), 0, 100);
  writeFile(NIGHT_FILE, String(nightDimEnabled ? 1 : 0) + "," + String(nightStartHour) + "," +
                        String(nightEndHour) + "," + String(nightBrightness));
  applyBrightness();
  webServer.send(200, "text/html", "<meta charset='utf-8'><h1>设置已保存</h1><p>设备即将重启。</p>");
  delay(500);
  ESP.restart();
}

void handleRestart() {
  webServer.send(200, "text/html",
                 "<!DOCTYPE html><html><body><h1>Restarting...</h1></body></html>");
  delay(500);
  ESP.restart();
}

void handleResetWifi() {
  webServer.send(200, "text/html",
                 "<!DOCTYPE html><html><body><h1>Resetting...</h1></body></html>");
  delay(500);
  wifiManager.resetSettings();
  LittleFS.remove(WIFI_SETTINGS_FILE);
  ESP.restart();
}

void handleUpdatePage() {
  String html;
  html.reserve(3072);
  html += "<!DOCTYPE html><html><head><meta charset='utf-8'><meta name='viewport' "
          "content='width=device-width,initial-scale=1'><title>OTA Update</title>";
  html += "<style>body{font-family:-apple-system,sans-serif;max-width:480px;margin:40px auto;"
          "padding:0 16px;color:#222} h1{font-size:20px;margin-bottom:4px}"
          ".bar{height:24px;background:#eee;border-radius:12px;overflow:hidden;margin:16px 0;display:none}"
          ".fill{height:100%;width:0%;background:#2563eb;transition:width .2s}"
          "#st{font-size:14px;color:#666;margin-top:8px;min-height:20px}"
          "input[type=file]{margin:16px 0;font-size:14px}"
          ".btn{padding:12px 24px;border:none;border-radius:8px;background:#2563eb;color:#fff;"
          "font-size:15px;font-weight:600;cursor:pointer} .btn:disabled{opacity:.5;cursor:not-allowed}"
          ".back{display:inline-block;margin-top:20px;color:#2563eb;font-size:14px}</style></head><body>";
  html += "<h1>OTA \xe5\x9b\xba\xe4\xbb\xb6\xe5\x8d\x87\xe7\xba\xa7</h1>";
  html += "<p style='font-size:13px;color:#888'>\xe9\x80\x89\xe6\x8b\xa9 firmware.bin\xef\xbc\x8c\xe4\xb8\x8a\xe4\xbc\xa0\xe5\x90\x8e\xe8\xae\xbe\xe5\xa4\x87\xe8\x87\xaa\xe5\x8a\xa8\xe5\x86\x99\xe5\x85\xa5\xe5\xb9\xb6\xe9\x87\x8d\xe5\x90\xaf\xef\xbc\x8c\xe5\x85\xa8\xe7\xa8\x8b\xe7\xba\xa6 1-2 \xe5\x88\x86\xe9\x92\x9f\xe3\x80\x82</p>";
  html += "<form id='f'><input type='file' id='file' accept='.bin'>"
          "<div class='bar' id='bar'><div class='fill' id='fill'></div></div>"
          "<div id='st'></div>"
          "<button class='btn' id='btn' type='submit'>\xe5\xbc\x80\xe5\xa7\x8b\xe4\xb8\x8a\xe4\xbc\xa0</button></form>";
  html += "<a class='back' href='/'>&larr; \xe8\xbf\x94\xe5\x9b\x9e\xe7\xae\xa1\xe7\x90\x86\xe9\xa1\xb5</a>";
  html += "<script>document.getElementById('f').addEventListener('submit',function(e){"
          "e.preventDefault();"
          "var file=document.getElementById('file').files[0];"
          "var st=document.getElementById('st');"
          "if(!file){st.textContent='请先选择固件文件';return;}"
          "var fd=new FormData();fd.append('update',file,'firmware.bin');"
          "var xhr=new XMLHttpRequest();xhr.open('POST','/update');"
          "document.getElementById('bar').style.display='block';"
          "document.getElementById('btn').disabled=true;"
          "xhr.upload.onprogress=function(ev){if(ev.lengthComputable){"
          "var pct=Math.round(ev.loaded/ev.total*100);"
          "document.getElementById('fill').style.width=pct+'%';"
          "st.textContent='上传中 '+pct+'% ('+Math.round(ev.loaded/1024)+' / '+Math.round(ev.total/1024)+' KB)';}};"
          "xhr.upload.onload=function(){document.getElementById('fill').style.width='100%';"
          "st.textContent='上传完成，设备正在写入固件，请勿断电...';};"
          "xhr.onload=function(){"
          "if(xhr.status===200&&xhr.responseText.indexOf('Success')>=0){"
          "st.textContent='写入成功，设备重启中，15 秒后返回管理页...';"
          "setTimeout(function(){location.href='/';},15000);}else{"
          "st.textContent='升级失败，请检查固件文件后重试。';"
          "document.getElementById('btn').disabled=false;}};"
          "xhr.onerror=function(){st.textContent='网络错误，请检查设备连接。';"
          "document.getElementById('btn').disabled=false;};"
          "xhr.send(fd);});</script></body></html>";
  webServer.send(200, "text/html", html);
}

void handleLogsTxt() {
  String out;
  out.reserve(logCount * 64);
  int start = (logHead - logCount + LOG_LINES) % LOG_LINES;
  for (int i = 0; i < logCount; i++) {
    out += logRing[(start + i) % LOG_LINES];
    out += '\n';
  }
  webServer.send(200, "text/plain; charset=utf-8", out);
}

void handleLogs() {
  String html;
  html.reserve(2048);
  html += "<!DOCTYPE html><html><head><meta charset='utf-8'><meta name='viewport' "
          "content='width=device-width,initial-scale=1'><title>Logs</title>";
  html += "<style>body{background:#0d1117;color:#c9d1d9;font-family:ui-monospace,Menlo,monospace;"
          "margin:0;padding:12px} h1{font-size:15px;color:#58a6ff;margin:0 0 8px;font-family:sans-serif} "
          "h1 a{color:#58a6ff;font-size:12px;text-decoration:none;margin-left:10px} "
          "#log{white-space:pre-wrap;word-break:break-all;font-size:12px;line-height:1.6;"
          "background:#010409;border:1px solid #30363d;border-radius:6px;padding:10px;"
          "min-height:60vh;max-height:80vh;overflow-y:auto}</style></head><body>";
  html += "<h1>\xe8\xbf\x90\xe8\xa1\x8c\xe6\x97\xa5\xe5\xbf\x97<a href='/'>&larr; \xe8\xbf\x94\xe5\x9b\x9e\xe7\xae\xa1\xe7\x90\x86\xe9\xa1\xb5</a></h1>";
  html += "<div id='log'>loading...</div>";
  html += "<script>var el=document.getElementById('log');"
          "function load(){fetch('/logs.txt').then(function(r){return r.text()}).then(function(t){"
          "var bottom=(el.scrollHeight-el.scrollTop-el.clientHeight)<40;"
          "el.textContent=t;"
          "if(bottom)el.scrollTop=el.scrollHeight;}).catch(function(){});}"
          "load();setInterval(load,3000);</script></body></html>";
  webServer.send(200, "text/html", html);
}

void setupWebServer() {
  webServer.on("/", handleRoot);
  webServer.on("/settings", HTTP_POST, handleSettings);
  webServer.on("/restart", HTTP_POST, handleRestart);
  webServer.on("/reset-wifi", HTTP_POST, handleResetWifi);
  webServer.on("/update", HTTP_GET, handleUpdatePage);
  webServer.on("/logs", HTTP_GET, handleLogs);
  webServer.on("/logs.txt", HTTP_GET, handleLogsTxt);
  httpUpdater.setup(&webServer);
  webServer.begin();
  logf("[web] http://%s/\n", WiFi.localIP().toString().c_str());
}

// ---- NTP ----
unsigned long lastNtpMs = 0;

void setupNTP() {
  configTime(8 * 3600, 0, "pool.ntp.org", "time.nist.gov");
  logf("[ntp] start sync");
}

bool ntpDone() {
  time_t now;
  time(&now);
  struct tm *ti = localtime(&now);
  return ti->tm_year > (2024 - 1900);
}

// ---- Weather (non-blocking) ----
struct WeatherData {
  int temp = 0;
  int humidity = -1;
  int windSpeed = -1;
  int aqi = -1;
  String condition;
  bool valid = false;
  unsigned long lastFetchMs = 0;
  unsigned long lastAttemptMs = 0;
};
WeatherData weather;

struct ForecastDay {
  String date;
  int code = 0;
  int tmin = 0;
  int tmax = 0;
};
ForecastDay fDays[3];
bool forecastValid = false;

const bool WEATHER_ENABLED = true;
const unsigned long WTHR_INTERVAL = 10 * 60 * 1000UL;
const unsigned long WTHR_RETRY_INTERVAL = 10 * 60 * 1000UL;
bool weatherFetching = false;
float weatherLat = 0;
float weatherLon = 0;

struct OilData {
  String p92;
  String p95;
  String p98;
  String diesel;
  String nextUpdate;
  bool valid = false;
  unsigned long lastFetchMs = 0;
  unsigned long lastAttemptMs = 0;
};
OilData oil;
bool oilFetching = false;
const unsigned long OIL_INTERVAL = 12UL * 60UL * 60UL * 1000UL;
const unsigned long OIL_RETRY_INTERVAL = 30UL * 60UL * 1000UL;

String urlEncode(const String &value) {
  String out;
  const char *hex = "0123456789ABCDEF";
  for (unsigned int i = 0; i < value.length(); i++) {
    uint8_t c = value.charAt(i);
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out += (char)c;
    else if (c == ' ') out += '+';
    else { out += '%'; out += hex[c >> 4]; out += hex[c & 15]; }
  }
  return out;
}

bool httpsGetJson(const String &url, JsonDocument &doc) {
  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.setTimeout(2000);
  if (!http.begin(client, url)) return false;
  int code = http.GET();
  if (code != 200 || http.getSize() > 4096) { http.end(); return false; }
  String body = http.getString();
  http.end();
  if (body.length() > 4096) return false;
  return deserializeJson(doc, body) == DeserializationError::Ok;
}

void fetchWeather() {
  if (weatherFetching) return;
  weatherFetching = true;
  weather.lastAttemptMs = millis();

  logf("[wthr] fetching %s...\n", weatherCity.c_str());
  JsonDocument geo;
  String geoUrl = "https://geocoding-api.open-meteo.com/v1/search?count=1&language=en&name=" + urlEncode(weatherCity);
  if (!httpsGetJson(geoUrl, geo) || !geo["results"][0]["latitude"].is<float>()) {
    logf("[wthr] geocoding failed");
    weatherFetching = false;
    return;
  }
  weatherLat = geo["results"][0]["latitude"].as<float>();
  weatherLon = geo["results"][0]["longitude"].as<float>();
  JsonDocument forecast;
  String forecastUrl = "https://api.open-meteo.com/v1/forecast?latitude=" + String(weatherLat, 4) +
                       "&longitude=" + String(weatherLon, 4) +
                       "&current=temperature_2m,relative_humidity_2m,wind_speed_10m,weather_code" +
                       "&daily=weather_code,temperature_2m_max,temperature_2m_min&forecast_days=4&timezone=auto";
  if (httpsGetJson(forecastUrl, forecast)) {
    JsonObject current = forecast["current"];
    weather.temp = (int)round(current["temperature_2m"].as<float>());
    weather.humidity = current["relative_humidity_2m"] | -1;
    weather.windSpeed = (int)round(current["wind_speed_10m"].as<float>());
    weather.condition = String((int)(current["weather_code"] | 0));
    weather.valid = true;
    weather.lastFetchMs = weather.lastAttemptMs;
    JsonArray fTimes = forecast["daily"]["time"];
    JsonArray fCodes = forecast["daily"]["weather_code"];
    JsonArray fMax = forecast["daily"]["temperature_2m_max"];
    JsonArray fMin = forecast["daily"]["temperature_2m_min"];
    if (fTimes.size() >= 4) {
      for (int i = 0; i < 3; i++) {
        fDays[i].date = fTimes[i + 1].as<String>();
        fDays[i].code = fCodes[i + 1] | 0;
        fDays[i].tmax = (int)round(fMax[i + 1].as<float>());
        fDays[i].tmin = (int)round(fMin[i + 1].as<float>());
      }
      forecastValid = true;
      logf("[wthr] forecast: %s %d~%d, %s %d~%d, %s %d~%d\n",
                    fDays[0].date.c_str(), fDays[0].tmin, fDays[0].tmax,
                    fDays[1].date.c_str(), fDays[1].tmin, fDays[1].tmax,
                    fDays[2].date.c_str(), fDays[2].tmin, fDays[2].tmax);
    }
    logf("[wthr] %dC code:%s hum:%d wind:%d\n", weather.temp, weather.condition.c_str(), weather.humidity, weather.windSpeed);
  } else {
    logf("[wthr] forecast failed");
  }
  JsonDocument aq;
  String aqUrl = "https://air-quality-api.open-meteo.com/v1/air-quality?latitude=" + String(weatherLat, 4) +
                 "&longitude=" + String(weatherLon, 4) + "&current=us_aqi&timezone=auto";
  if (httpsGetJson(aqUrl, aq)) {
    weather.aqi = aq["current"]["us_aqi"] | -1;
    logf("[wthr] aqi:%d\n", weather.aqi);
  } else {
    logf("[wthr] aqi fetch failed");
  }
  weatherFetching = false;
}

bool extractOilValues(const String &html, String values[4]) {
  int section = html.indexOf("id=\"youjia\"");
  if (section < 0) return false;

  int cursor = section;
  for (int i = 0; i < 4; i++) {
    int start = html.indexOf("<dd>", cursor);
    if (start < 0) return false;
    start += 4;
    int end = html.indexOf("</dd>", start);
    if (end < 0) return false;
    values[i] = html.substring(start, end);
    int unit = values[i].indexOf('(');
    if (unit >= 0) values[i] = values[i].substring(0, unit);
    values[i].trim();
    if (!values[i].length()) return false;
    cursor = end + 5;
  }
  return true;
}

String oilTextAfter(const String &html, const String &start) {
  int pos = html.indexOf(start);
  if (pos < 0) return "NEXT UPDATE --";
  pos += start.length();
  int monthEnd = html.indexOf("月", pos);
  int dayEnd = monthEnd < 0 ? -1 : html.indexOf("日", monthEnd);
  int hourEnd = dayEnd < 0 ? -1 : html.indexOf("时", dayEnd);
  if (monthEnd < 0 || dayEnd < 0 || hourEnd < 0) return "NEXT UPDATE --";
  String month = html.substring(pos, monthEnd);
  String day = html.substring(monthEnd + 3, dayEnd);
  String hour = html.substring(dayEnd + 3, hourEnd);
  String result = "NEXT ";
  if (month.length() == 1) result += "0";
  result += month + "/";
  if (day.length() == 1) result += "0";
  result += day + " " + hour + ":00";
  return result;
}

void fetchOil() {
  if (oilFetching) return;
  oilFetching = true;
  oil.lastAttemptMs = millis();
  String path = oilPath;
  path.replace("http://www.qiyoujiage.com/", "");
  path.replace("https://www.qiyoujiage.com/", "");
  path.replace("http://m.qiyoujiage.com/", "");
  path.replace("https://m.qiyoujiage.com/", "");
  if (path.startsWith("/")) path.remove(0, 1);
  if (path.endsWith(".shtml")) path.remove(path.length() - 6);
  String url = "http://www.qiyoujiage.com/" + path + ".shtml";
  logf("[oil] fetching %s...\n", url.c_str());

  WiFiClient client;
  HTTPClient http;
  http.setTimeout(4000);
  if (!http.begin(client, url)) {
    logf("[oil] begin failed");
    oilFetching = false;
    return;
  }
  http.addHeader("User-Agent", "Mozilla/5.0 (Windows NT 10.0; Win64; x64)");
  int code = http.GET();
  if (code != HTTP_CODE_OK) {
    logf("[oil] http failed: %d\n", code);
    http.end();
    oilFetching = false;
    return;
  }

  // Prices appear within the first ~6KB of the page; read at most 9KB to bound heap use.
  WiFiClient *stream = http.getStreamPtr();
  String html;
  html.reserve(9216);
  unsigned long start = millis();
  while ((int)html.length() < 9000 && millis() - start < 6000) {
    int avail = stream->available();
    if (avail > 0) {
      uint8_t buf[512];
      int room = 9000 - (int)html.length();
      int n = avail < room ? avail : room;
      if (n > (int)sizeof(buf)) n = sizeof(buf);
      n = stream->readBytes(buf, n);
      for (int i = 0; i < n; i++) html += (char)buf[i];
    } else {
      if (!http.connected()) break;
      delay(1);
    }
  }
  http.end();
  logf("[oil] response: %d bytes\n", html.length());

  String values[4];
  if (!extractOilValues(html, values)) {
    logf("[oil] parse failed");
    oilFetching = false;
    return;
  }
  oil.p92 = values[0];
  oil.p95 = values[1];
  oil.p98 = values[2];
  oil.diesel = values[3];
  oil.nextUpdate = oilTextAfter(html, "下次油价");
  oil.valid = true;
  oil.lastFetchMs = oil.lastAttemptMs;
  logf("[oil] 92:%s 95:%s 98:%s diesel:%s\n", oil.p92.c_str(), oil.p95.c_str(), oil.p98.c_str(), oil.diesel.c_str());
  oilFetching = false;
}

// ---- Kimi Code usage ----
struct KimiData {
  int limit5 = 0, rem5 = -1;
  int limitW = 0, remW = -1;
  String reset5, resetW;
  String level;
  bool valid = false;
  unsigned long lastFetchMs = 0;
  unsigned long lastAttemptMs = 0;
};
KimiData kimi;
bool kimiFetching = false;
const unsigned long KIMI_INTERVAL = 5UL * 60UL * 1000UL;

String isoToLocal(const String &iso) {
  if (iso.length() < 16) return "--";
  int mo = iso.substring(5, 7).toInt();
  int dd = iso.substring(8, 10).toInt();
  int hh = iso.substring(11, 13).toInt();
  int mi = iso.substring(14, 16).toInt();
  hh += 8;
  if (hh >= 24) {
    hh -= 24;
    dd++;
    static const int DIM[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    int yy = iso.substring(0, 4).toInt();
    int dim = DIM[mo - 1] + (mo == 2 && ((yy % 4 == 0 && yy % 100 != 0) || yy % 400 == 0) ? 1 : 0);
    if (dd > dim) { dd = 1; mo++; if (mo > 12) mo = 1; }
  }
  char buf[16];
  snprintf(buf, sizeof(buf), "%02d/%02d %02d:%02d", mo, dd, hh, mi);
  return String(buf);
}

void fetchKimi() {
  if (kimiFetching) return;
  kimi.lastAttemptMs = millis();
  if (!kimiToken.length()) {
    logf("[kimi] no token, set it in web settings");
    return;
  }
  kimiFetching = true;
  logf("[kimi] fetching usage...");

  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.setTimeout(3000);
  if (!http.begin(client, "https://api.kimi.com/coding/v1/usages")) {
    logf("[kimi] begin failed");
    kimiFetching = false;
    return;
  }
  http.addHeader("Authorization", "Bearer " + kimiToken);
  int code = http.GET();
  if (code != HTTP_CODE_OK) {
    logf("[kimi] http failed: %d\n", code);
    http.end();
    kimiFetching = false;
    return;
  }
  String body = http.getString();
  http.end();
  if (body.length() > 4096) body = body.substring(0, 4096);

  JsonDocument doc;
  if (deserializeJson(doc, body) != DeserializationError::Ok) {
    logf("[kimi] parse failed");
    kimiFetching = false;
    return;
  }
  JsonObject usage = doc["usage"];
  JsonObject d5 = doc["limits"][0]["detail"];
  kimi.limitW = usage["limit"].as<String>().toInt();
  kimi.remW = usage["remaining"].as<String>().toInt();
  kimi.resetW = usage["resetTime"].as<String>();
  kimi.limit5 = d5["limit"].as<String>().toInt();
  kimi.rem5 = d5["remaining"].as<String>().toInt();
  kimi.reset5 = d5["resetTime"].as<String>();
  kimi.level = doc["user"]["membership"]["level"].as<String>();
  if (kimi.level.startsWith("LEVEL_")) kimi.level.remove(0, 6);
  if (kimi.limit5 <= 0 || kimi.limitW <= 0) {
    logf("[kimi] empty limits");
    kimiFetching = false;
    return;
  }
  kimi.valid = true;
  kimi.lastFetchMs = kimi.lastAttemptMs;
  logf("[kimi] 5h:%d/%d week:%d/%d level:%s\n", kimi.rem5, kimi.limit5, kimi.remW, kimi.limitW, kimi.level.c_str());
  kimiFetching = false;
}

// ---- Display helpers ----
int prevH = -1, prevM = -1, prevS = -1;
int prevD = -1, prevMo = -1;
int prevWt = -999;
int prevAqi = -999;
String prevWc;
bool clockDrawn = false;

const char *weatherLabel(int code) {
  if (code <= 1) return "CLEAR";
  if (code <= 3) return "CLOUDY";
  if (code == 45 || code == 48) return "FOG";
  if (code >= 51 && code <= 67) return "RAIN";
  if (code >= 71 && code <= 77) return "SNOW";
  if (code >= 80 && code <= 82) return "SHOWERS";
  if (code >= 95) return "STORM";
  return "WEATHER";
}

const char *aqiLabel(int aqi) {
  if (aqi <= 50) return "GOOD";
  if (aqi <= 100) return "FAIR";
  if (aqi <= 150) return "USG";
  if (aqi <= 200) return "BAD";
  if (aqi <= 300) return "POOR";
  return "HAZ";
}

uint16_t aqiColor(int aqi) {
  if (aqi <= 50) return TFT_GREEN;
  if (aqi <= 100) return TFT_YELLOW;
  if (aqi <= 150) return TFT_ORANGE;
  if (aqi <= 200) return TFT_RED;
  if (aqi <= 300) return TFT_MAGENTA;
  return TFT_MAROON;
}

void drawWeatherIcon(int x, int y, int code, uint16_t color, uint16_t bg) {
  tft.fillRect(x, y, 52, 52, bg);

  if (code <= 1) {
    tft.fillCircle(x + 26, y + 26, 13, TFT_YELLOW);
    for (int i = 0; i < 8; i++) {
      float a = i * 0.7854f;
      tft.drawLine(x + 26 + cos(a) * 17, y + 26 + sin(a) * 17,
                   x + 26 + cos(a) * 22, y + 26 + sin(a) * 22, TFT_ORANGE);
    }
  } else if (code <= 3) {
    uint16_t cloud = code == 2 ? TFT_SKYBLUE : TFT_LIGHTGREY;
    tft.fillCircle(x + 18, y + 29, 12, cloud);
    tft.fillCircle(x + 31, y + 24, 15, cloud);
    tft.fillRect(x + 10, y + 29, 31, 12, cloud);
  } else if (code == 45 || code == 48) {
    for (int i = 0; i < 3; i++) {
      tft.drawFastHLine(x + 8, y + 17 + i * 10, 36, color);
    }
  } else {
    tft.fillCircle(x + 18, y + 24, 12, TFT_DARKGREY);
    tft.fillCircle(x + 32, y + 20, 15, TFT_DARKGREY);
    tft.fillRect(x + 9, y + 25, 34, 13, TFT_DARKGREY);
    if (code >= 71 && code <= 77) {
      for (int i = 0; i < 4; i++) tft.fillCircle(x + 13 + i * 9, y + 45, 2, TFT_WHITE);
    } else {
      for (int i = 0; i < 3; i++) {
        tft.drawLine(x + 15 + i * 11, y + 40, x + 12 + i * 11, y + 48, color);
      }
    }
  }
}

void drawWeatherIconSmall(int x, int y, int code, uint16_t color, uint16_t bg) {
  tft.fillRect(x, y, 36, 36, bg);
  if (code <= 1) {
    tft.fillCircle(x + 18, y + 18, 9, TFT_YELLOW);
    for (int i = 0; i < 8; i++) {
      float a = i * 0.7854f;
      tft.drawLine(x + 18 + (int)(cosf(a) * 12), y + 18 + (int)(sinf(a) * 12),
                   x + 18 + (int)(cosf(a) * 16), y + 18 + (int)(sinf(a) * 16), TFT_ORANGE);
    }
  } else if (code <= 3) {
    uint16_t cloud = code == 2 ? TFT_SKYBLUE : TFT_LIGHTGREY;
    tft.fillCircle(x + 13, y + 20, 8, cloud);
    tft.fillCircle(x + 23, y + 16, 10, cloud);
    tft.fillRect(x + 7, y + 20, 24, 8, cloud);
  } else if (code == 45 || code == 48) {
    for (int i = 0; i < 3; i++) tft.drawFastHLine(x + 6, y + 12 + i * 7, 24, color);
  } else {
    tft.fillCircle(x + 13, y + 17, 8, TFT_DARKGREY);
    tft.fillCircle(x + 23, y + 14, 10, TFT_DARKGREY);
    tft.fillRect(x + 6, y + 17, 26, 9, TFT_DARKGREY);
    if (code >= 71 && code <= 77) {
      for (int i = 0; i < 3; i++) tft.fillCircle(x + 10 + i * 8, y + 31, 2, TFT_WHITE);
    } else {
      for (int i = 0; i < 3; i++) tft.drawLine(x + 11 + i * 8, y + 28, x + 9 + i * 8, y + 34, color);
    }
  }
}

const char *WDAY_EN[] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};

int weekdayOfDate(int y, int m, int d) {
  if (m < 3) { m += 12; y--; }
  int k = y % 100, j = y / 100;
  int h = (d + 13 * (m + 1) / 5 + k + k / 4 + j / 4 + 5 * j) % 7;
  return (h + 6) % 7;
}

void getThemeColors(uint16_t &primary, uint16_t &accent, uint16_t &bg, uint16_t &cardBg, uint16_t &text, uint16_t &muted, uint16_t &divider) {
  switch (theme) {
    case 1:
      primary = TFT_CYAN;
      accent = TFT_BLUE;
      bg = TFT_BLACK;
      cardBg = TFT_NAVY;
      text = TFT_WHITE;
      muted = TFT_SKYBLUE;
      divider = TFT_DARKGREY;
      break;
    case 2:
      primary = TFT_GREEN;
      accent = TFT_GREENYELLOW;
      bg = TFT_BLACK;
      cardBg = 0x0320;
      text = TFT_WHITE;
      muted = TFT_GREENYELLOW;
      divider = 0x0410;
      break;
    case 3:
      primary = TFT_ORANGE;
      accent = TFT_YELLOW;
      bg = TFT_BLACK;
      cardBg = 0x2104;
      text = TFT_WHITE;
      muted = TFT_YELLOW;
      divider = 0x4200;
      break;
    default:
      primary = TFT_WHITE;
      accent = TFT_CYAN;
      bg = TFT_BLACK;
      cardBg = 0x1082;
      text = TFT_WHITE;
      muted = TFT_DARKGREY;
      divider = TFT_DARKGREY;
  }
}

void drawClockScreen() {
  time_t now;
  time(&now);
  struct tm *ti = localtime(&now);

  uint16_t primary, accent, bg, cardBg, text, muted, divider;
  getThemeColors(primary, accent, bg, cardBg, text, muted, divider);

  if (!clockDrawn) {
    tft.fillScreen(bg);
    // Header: subtle top bar
    tft.fillRect(0, 0, 240, 20, cardBg);
    tft.setTextDatum(TL_DATUM);
    tft.setTextColor(muted, cardBg);
    tft.drawString("MY CLOCK", 10, 5, 1);
    tft.setTextDatum(TR_DATUM);
    tft.drawString(WiFi.localIP().toString(), 230, 5, 1);
    clockDrawn = true;
    logf("[clock] initialized");
  }

  int h = ti->tm_hour, m = ti->tm_min, s = ti->tm_sec;
  int d = ti->tm_mday, mo = ti->tm_mon + 1;

  // Large time display - centered and prominent
  if (h != prevH || m != prevM || s != prevS) {
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(primary, bg);
    char buf[9];
    snprintf(buf, sizeof(buf), "%02d:%02d:%02d", h, m, s);
    tft.drawString(buf, 120, 65, 6);
    prevH = h; prevM = m;
    prevS = s;
  }

  // Date and uptime row
  if (d != prevD || mo != prevMo) {
    tft.fillRect(0, 100, 240, 20, bg);
    char buf[24];
    snprintf(buf, sizeof(buf), "%04d-%02d-%02d", ti->tm_year + 1900, mo, d);
    tft.setTextDatum(TL_DATUM);
    tft.setTextColor(muted, bg);
    tft.drawString(buf, 15, 102, 2);
    tft.setTextDatum(TR_DATUM);
    snprintf(buf, sizeof(buf), "UP %02d:%02d", h, m);
    tft.drawString(buf, 225, 103, 1);
    prevD = d; prevMo = mo;
  }

  // Weather card - cleaner design with better spacing
  if (weather.valid && (weather.temp != prevWt || weather.condition != prevWc || weather.aqi != prevAqi)) {
    prevWt = weather.temp; prevWc = weather.condition; prevAqi = weather.aqi;

    // Card with rounded corners
    int cardX = 10, cardY = 130, cardW = 220, cardH = 90;
    tft.fillRoundRect(cardX, cardY, cardW, cardH, 10, cardBg);
    tft.drawRoundRect(cardX, cardY, cardW, cardH, 10, divider);

    // Weather icon on the left
    int code = weather.condition.toInt();
    drawWeatherIcon(cardX + 12, cardY + 19, code, accent, cardBg);

    // City name and temperature
    tft.setTextDatum(TL_DATUM);
    tft.setTextColor(muted, cardBg);
    String city = weatherCity;
    if (city.length() > 15) city = city.substring(0, 15);
    tft.drawString(city, cardX + 72, cardY + 12, 1);

    tft.setTextColor(primary, cardBg);
    char buf[16];
    snprintf(buf, sizeof(buf), "%d C", weather.temp);
    tft.drawString(buf, cardX + 72, cardY + 28, 4);

    // Weather condition label
    tft.setTextColor(accent, cardBg);
    tft.drawString(weatherLabel(code), cardX + 150, cardY + 42, 1);

    // AQI with color-coded severity
    if (weather.aqi >= 0) {
      tft.setTextColor(muted, cardBg);
      tft.drawString("AQI", cardX + 150, cardY + 56, 1);
      tft.setTextColor(aqiColor(weather.aqi), cardBg);
      snprintf(buf, sizeof(buf), "%d %s", weather.aqi, aqiLabel(weather.aqi));
      tft.drawString(buf, cardX + 172, cardY + 56, 1);
    }

    // Humidity and wind on bottom row
    tft.setTextColor(muted, cardBg);
    tft.drawString("HUM", cardX + 72, cardY + 68, 1);
    tft.setTextColor(text, cardBg);
    snprintf(buf, sizeof(buf), "%d%%", weather.humidity);
    tft.drawString(buf, cardX + 105, cardY + 68, 1);

    tft.setTextColor(muted, cardBg);
    tft.drawString("WIND", cardX + 150, cardY + 68, 1);
    tft.setTextColor(text, cardBg);
    snprintf(buf, sizeof(buf), "%dkm/h", weather.windSpeed);
    tft.drawString(buf, cardX + 185, cardY + 68, 1);
  }

  // Footer
  if (clockDrawn) {
    tft.setTextDatum(TL_DATUM);
    tft.setTextColor(muted, bg);
    tft.drawString("WIFI", 10, 224, 1);
    tft.setTextDatum(TR_DATUM);
    tft.drawString("v" FW_VERSION, 230, 224, 1);
  }
}

void resetClockRender() {
  clockDrawn = false;
  prevH = -1;
  prevM = -1;
  prevS = -1;
  prevD = -1;
  prevMo = -1;
  prevWt = -999;
  prevAqi = -999;
  prevWc = "";
}

void drawOilScreen() {
  uint16_t primary, accent, bg, cardBg, text, muted, divider;
  getThemeColors(primary, accent, bg, cardBg, text, muted, divider);
  tft.fillScreen(bg);

  // Header bar
  tft.fillRect(0, 0, 240, 22, cardBg);
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(muted, cardBg);
  tft.drawString("FUEL PRICE", 10, 6, 2);
  tft.setTextDatum(TR_DATUM);
  tft.drawString(oilPath, 230, 8, 1);

  // Main price card
  int cardX = 10, cardY = 32, cardW = 220, cardH = 160;
  tft.fillRoundRect(cardX, cardY, cardW, cardH, 10, cardBg);
  tft.drawRoundRect(cardX, cardY, cardW, cardH, 10, divider);

  // Section header
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(muted, cardBg);
  tft.drawString("FUEL TYPE", 20, 44, 1);
  tft.setTextDatum(TR_DATUM);
  tft.drawString("PRICE (CNY/L)", 220, 44, 1);

  // Divider line under header
  tft.fillRect(20, 58, 200, 1, divider);

  // Price rows with better spacing
  int rowY = 72;
  int rowSpacing = 28;

  // 92
  tft.setTextColor(primary, cardBg);
  tft.setTextDatum(TL_DATUM);
  tft.drawString("92", 30, rowY, 2);
  tft.setTextDatum(TR_DATUM);
  tft.setTextColor(text, cardBg);
  tft.drawString(oil.p92, 200, rowY, 2);

  // 95
  rowY += rowSpacing;
  tft.setTextColor(primary, cardBg);
  tft.setTextDatum(TL_DATUM);
  tft.drawString("95", 30, rowY, 2);
  tft.setTextDatum(TR_DATUM);
  tft.setTextColor(text, cardBg);
  tft.drawString(oil.p95, 200, rowY, 2);

  // 98
  rowY += rowSpacing;
  tft.setTextColor(primary, cardBg);
  tft.setTextDatum(TL_DATUM);
  tft.drawString("98", 30, rowY, 2);
  tft.setTextDatum(TR_DATUM);
  tft.setTextColor(text, cardBg);
  tft.drawString(oil.p98, 200, rowY, 2);

  // Diesel (0)
  rowY += rowSpacing;
  tft.setTextColor(accent, cardBg);
  tft.setTextDatum(TL_DATUM);
  tft.drawString("DIESEL", 30, rowY, 2);
  tft.setTextDatum(TR_DATUM);
  tft.setTextColor(text, cardBg);
  tft.drawString(oil.diesel, 200, rowY, 2);

  // Next update time
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(accent, bg);
  tft.drawString("NEXT UPDATE", 15, 208, 1);
  tft.setTextColor(text, bg);
  String update = oil.nextUpdate.length() ? oil.nextUpdate : "--";
  if (update.length() > 20) update = update.substring(0, 20);
  tft.drawString(update, 105, 208, 1);

  // Footer
  tft.setTextColor(muted, bg);
  tft.drawString("Prices from qiyoujiage.com", 10, 226, 1);
  tft.setTextDatum(TR_DATUM);
  tft.drawString("2 / 4", 230, 226, 1);
}

void drawForecastScreen() {
  uint16_t primary, accent, bg, cardBg, text, muted, divider;
  getThemeColors(primary, accent, bg, cardBg, text, muted, divider);
  tft.fillScreen(bg);

  tft.fillRect(0, 0, 240, 22, cardBg);
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(muted, cardBg);
  tft.drawString("FORECAST", 10, 6, 2);
  tft.setTextDatum(TR_DATUM);
  String city = weatherCity;
  if (city.length() > 14) city = city.substring(0, 14);
  tft.drawString(city, 230, 8, 1);

  int cardX = 10, cardY = 32, cardW = 220, cardH = 156;
  tft.fillRoundRect(cardX, cardY, cardW, cardH, 10, cardBg);
  tft.drawRoundRect(cardX, cardY, cardW, cardH, 10, divider);

  if (!forecastValid) {
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(muted, cardBg);
    tft.drawString("NO DATA", 120, 110, 2);
  } else {
    char buf[24];
    for (int i = 0; i < 3; i++) {
      int y = cardY + 10 + i * 48;
      int yy = fDays[i].date.substring(0, 4).toInt();
      int mm = fDays[i].date.substring(5, 7).toInt();
      int dd = fDays[i].date.substring(8, 10).toInt();
      snprintf(buf, sizeof(buf), "%02d/%02d", mm, dd);
      tft.setTextDatum(TL_DATUM);
      tft.setTextColor(text, cardBg);
      tft.drawString(buf, 22, y + 6, 2);
      tft.setTextColor(muted, cardBg);
      tft.drawString(WDAY_EN[weekdayOfDate(yy, mm, dd)], 22, y + 26, 1);
      drawWeatherIconSmall(100, y + 4, fDays[i].code, accent, cardBg);
      snprintf(buf, sizeof(buf), "%d~%dC", fDays[i].tmin, fDays[i].tmax);
      tft.setTextDatum(TR_DATUM);
      tft.setTextColor(primary, cardBg);
      tft.drawString(buf, 215, y + 14, 2);
      if (i < 2) tft.fillRect(22, y + 44, 190, 1, divider);
    }
  }

  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(muted, bg);
  tft.drawString("open-meteo.com", 10, 226, 1);
  tft.setTextDatum(TR_DATUM);
  tft.drawString("3 / 4", 230, 226, 1);
}

void drawUsageCard(int cardX, int cardY, int cardW, int cardH,
                   const char *title, int remaining, int limit, const String &resetIso,
                   uint16_t bg, uint16_t cardBg, uint16_t divider,
                   uint16_t text, uint16_t muted) {
  tft.fillRoundRect(cardX, cardY, cardW, cardH, 10, cardBg);
  tft.drawRoundRect(cardX, cardY, cardW, cardH, 10, divider);

  int pct = limit > 0 ? remaining * 100 / limit : 0;
  uint16_t c = pct > 50 ? TFT_GREEN : pct > 20 ? TFT_YELLOW : TFT_RED;

  char buf[24];
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(muted, cardBg);
  tft.drawString(title, cardX + 12, cardY + 12, 1);

  snprintf(buf, sizeof(buf), "%d%%", pct);
  tft.setTextDatum(TR_DATUM);
  tft.setTextColor(c, cardBg);
  tft.drawString(buf, cardX + cardW - 12, cardY + 4, 4);

  snprintf(buf, sizeof(buf), "%d / %d LEFT", remaining, limit);
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(text, cardBg);
  tft.drawString(buf, cardX + 12, cardY + 34, 2);

  int bx = cardX + 12, by = cardY + 54, bw = cardW - 24, bh = 12;
  tft.fillRoundRect(bx, by, bw, bh, 6, bg);
  int fill = bw * pct / 100;
  if (fill > 4) tft.fillRoundRect(bx, by, fill, bh, 6, c);
  else if (fill > 0) tft.fillRect(bx, by, fill, bh, c);
  tft.drawRoundRect(bx, by, bw, bh, 6, divider);

  tft.setTextColor(muted, cardBg);
  tft.drawString("RESET " + isoToLocal(resetIso), cardX + 12, cardY + 70, 1);
}

void drawKimiScreen() {
  uint16_t primary, accent, bg, cardBg, text, muted, divider;
  getThemeColors(primary, accent, bg, cardBg, text, muted, divider);
  tft.fillScreen(bg);

  tft.fillRect(0, 0, 240, 22, cardBg);
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(muted, cardBg);
  tft.drawString("KIMI USAGE", 10, 6, 2);
  tft.setTextDatum(TR_DATUM);
  tft.drawString(kimi.valid ? kimi.level : "", 230, 8, 1);

  if (!kimiToken.length()) {
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(muted, bg);
    tft.drawString("SET TOKEN IN", 120, 105, 2);
    tft.drawString("WEB SETTINGS", 120, 125, 2);
  } else if (!kimi.valid) {
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(muted, bg);
    tft.drawString("LOADING...", 120, 115, 2);
  } else {
    drawUsageCard(10, 32, 220, 86, "5-HOUR WINDOW", kimi.rem5, kimi.limit5, kimi.reset5,
                  bg, cardBg, divider, text, muted);
    drawUsageCard(10, 126, 220, 86, "WEEKLY QUOTA", kimi.remW, kimi.limitW, kimi.resetW,
                  bg, cardBg, divider, text, muted);
  }

  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(muted, bg);
  tft.drawString("api.kimi.com", 10, 226, 1);
  tft.setTextDatum(TR_DATUM);
  tft.drawString("4 / 4", 230, 226, 1);
}

// ---- State machine ----
enum State { ST_PORTAL, ST_INFO, ST_CLOCK, ST_OIL, ST_FORECAST, ST_KIMI };
State st = ST_PORTAL;
unsigned long last500ms = 0;
unsigned long lastScreenSwitchMs = 0;
const unsigned long SCREEN_INTERVAL = 15000UL;

void drawInfoScreen() {
  tft.fillScreen(TFT_BLACK);
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(TFT_GREEN, TFT_BLACK);
  tft.drawString("WiFi connected!", 8, 20, 2);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.drawString("IP:", 8, 55, 2);
  tft.setTextColor(TFT_YELLOW, TFT_BLACK);
  tft.drawString(WiFi.localIP().toString(), 8, 75, 2);
  tft.setTextColor(TFT_DARKGREY, TFT_BLACK);
  tft.drawString("Syncing...", 8, 115, 2);
  tft.setTextColor(TFT_GREENYELLOW, TFT_BLACK);
  tft.drawString("Admin: " + WiFi.localIP().toString(), 8, 155, 2);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.drawString("v" FW_VERSION, 8, 215, 2);
}

void setup() {
  Serial.begin(115200);
  Serial.println();
  logf("[boot] " FW_VERSION);

  loadSettings();

  tft.init();
  tft.setRotation(0);
  tft.fillScreen(TFT_BLACK);
  analogWriteFreq(BRIGHTNESS_PWM_FREQ);
  analogWriteRange(100);
  applyBrightness();

  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.drawString("Booting...", 8, 100, 2);
  tft.setTextColor(TFT_DARKGREY, TFT_BLACK);
  tft.drawString("v" FW_VERSION, 8, 125, 2);
  logf("[boot] setupWiFi");

  setupWiFi();
}

void loop() {
  if (defaultWifiAttempt && !wifiPortalStarted && WiFi.status() != WL_CONNECTED &&
      (long)(millis() - defaultWifiDeadlineMs) >= 0) {
    defaultWifiAttempt = false;
    logf("[wifi] compiled WiFi failed, opening setup portal");
    startConfigPortal();
  }

  wifiManager.process();

  // When WiFi first connects: start web server + show info screen
  if (WiFi.status() == WL_CONNECTED && !webServerStarted) {
    webServerStarted = true;
    setupWebServer();
    if (st == ST_PORTAL) {
      st = ST_INFO;
      drawInfoScreen();
      setupNTP();
      lastNtpMs = millis();
      logf("[boot] WiFi connected -> info screen");
    }
  }
  if (webServerStarted) webServer.handleClient();
  if (WiFi.status() != WL_CONNECTED) {
    ESP.wdtFeed();
    return;
  }

  unsigned long now = millis();

  // NTP sync check (every 2s, non-blocking)
  if (st == ST_INFO && !ntpSynced && now - lastNtpMs >= 2000) {
    lastNtpMs = now;
    if (ntpDone()) {
      ntpSynced = true;
      logf("[ntp] synced");
      st = ST_CLOCK;
      resetClockRender();
      drawClockScreen();
      lastScreenSwitchMs = millis();
    } else {
      ESP.wdtFeed();
      setupNTP();
    }
  }

  // Periodic weather poll (every 10 min, non-blocking)
  if (WEATHER_ENABLED && ntpSynced && !weatherFetching &&
      (weather.lastAttemptMs == 0 || now - weather.lastAttemptMs >= WTHR_RETRY_INTERVAL) &&
      (!weather.valid || now - weather.lastFetchMs >= WTHR_INTERVAL)) {
    fetchWeather();
    if (st == ST_FORECAST && forecastValid) drawForecastScreen();
  }

  if (!oilFetching && ntpSynced &&
      (oil.lastAttemptMs == 0 || now - oil.lastAttemptMs >= OIL_RETRY_INTERVAL) &&
      (!oil.valid || now - oil.lastFetchMs >= OIL_INTERVAL)) {
    fetchOil();
    if (st == ST_OIL) drawOilScreen();
  }

  if (!kimiFetching && ntpSynced &&
      (kimi.lastAttemptMs == 0 || now - kimi.lastAttemptMs >= KIMI_INTERVAL)) {
    fetchKimi();
    if (st == ST_KIMI) drawKimiScreen();
  }

  // Night auto-dim check (every 1s, writes PWM only when target changes)
  static unsigned long lastDimCheckMs = 0;
  if (ntpSynced && now - lastDimCheckMs >= 1000) {
    lastDimCheckMs = now;
    applyBrightness();
  }

  if ((st == ST_CLOCK || st == ST_OIL || st == ST_FORECAST || st == ST_KIMI) && now - lastScreenSwitchMs >= SCREEN_INTERVAL) {
    if (st == ST_CLOCK) {
      st = ST_OIL;
      drawOilScreen();
    } else if (st == ST_OIL) {
      st = ST_FORECAST;
      drawForecastScreen();
    } else if (st == ST_FORECAST) {
      st = ST_KIMI;
      drawKimiScreen();
    } else {
      st = ST_CLOCK;
      resetClockRender();
      drawClockScreen();
    }
    lastScreenSwitchMs = now;
  }

  // Clock redraw (every 500ms)
  if (st == ST_CLOCK && now - last500ms >= 500) {
    last500ms = now;
    drawClockScreen();
  }

  ESP.wdtFeed();
}
