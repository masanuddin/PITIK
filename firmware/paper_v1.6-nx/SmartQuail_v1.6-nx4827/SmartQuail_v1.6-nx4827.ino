#include <WiFi.h>
#include <Firebase_ESP_Client.h>
#include <DHT.h>
#include <Wire.h>
#include <RTClib.h>
#include <time.h>
#include <esp_task_wdt.h>
#include <sys/time.h>
#include <esp_system.h>
#include <esp_heap_caps.h>   // [v1.2-log P1]
#include <driver/gpio.h>      // [v1.6] pull-up RX Nextion

// [v1.2-log P1] Penanda tahap, bertahan saat reset WDT (tidak ikut di-init)
RTC_NOINIT_ATTR uint32_t lastStage;
#define STAGE(x) (lastStage = (x))
uint32_t bootLastStage = 0;

#include <addons/TokenHelper.h>
#include <addons/RTDBHelper.h>

// ============================================================
// KONFIGURASI
// ============================================================
// Kredensial ada di secrets.h (JANGAN di-push ke GitHub)
#include "secrets.h"

#define DEVICE_ID  "ESP32-01"
#define FW_VERSION "v1.6-nx"   // v1.5 + filter RX Nextion (anti echo/noise) + fix WDT core 3.x

// ============================================================
// PIN
// ============================================================
#define DHT_PIN   4
#define DHT_TYPE  DHT22
#define MQ135_PIN 33
#define RELAY_FAN  26
#define RELAY_PUMP 27

// ============================================================
// NEXTION
// ============================================================
#define NEXTION_RX   16
#define NEXTION_TX   17
#define NEXTION_BAUD 9600

// HMI: PITIK_V1_2_4827.HMI  (NX4827T043_011, 480x272)
//   page 0 = dash, page 1 = set, page 2 = ctrl
//   Semua komponen yang diisi ESP32 bervscope GLOBAL -> ditulis "page.obj.attr=..."
//   Tombol layar mengirim 1 char: 1=FAN ON 2=FAN OFF 3=PUMP ON 4=PUMP OFF 6=TOGGLE MODE
//   Tombol TIDAK dikunci saat autoMode (auto-control bisa menimpa lagi di cek berikutnya).
#define MODE_TOGGLE_COOLDOWN 500UL      // anti dobel-tap untuk tombol mode
#define NX_RX_GAP_MS         20UL       // [v1.6] perintah tombol = 1 byte tunggal (diam >= 20 ms)
#define NX_STATUS_INTERVAL   1000UL     // cek header/setting tiap 1 detik (hanya kirim kalau berubah)
#define NX_FULL_REFRESH_MS   300000UL   // kirim ulang semua nilai tiap 5 menit (jaga-jaga)

// Warna RGB565 (sama dengan HMI)
#define NX_BG_NORMAL   6726    // banner hijau gelap
#define NX_BG_WARNING  18882   // banner oranye gelap
#define NX_BG_DANGER   18659   // banner merah gelap
#define NX_TXT_GREEN   11757
#define NX_TXT_RED     57994

// ============================================================
// TIMING
// ============================================================
#define SENSOR_INTERVAL        2000
#define FIREBASE_SEND_INTERVAL 5000
#define HISTORY_INTERVAL       300000
#define RECONNECT_INTERVAL     30000
#define COOLDOWN               300
#define WDT_TIMEOUT_S          10
#define HEARTBEAT_INTERVAL     60000
#define AUTO_CHECK_INTERVAL    5000
#define NTP_RESYNC_INTERVAL    3600000UL
#define SYNC_DEBOUNCE          400

// Exponential backoff Firebase
#define FB_BACKOFF_MIN  1000UL
#define FB_BACKOFF_MAX  60000UL

// Deteksi versi core ESP32 untuk API watchdog
#if defined(ESP_ARDUINO_VERSION) && defined(ESP_ARDUINO_VERSION_VAL)
  #if ESP_ARDUINO_VERSION >= ESP_ARDUINO_VERSION_VAL(3, 0, 0)
    #define WDT_CORE3
  #endif
#endif

// ============================================================
// OBJECTS
// ============================================================
DHT        dht(DHT_PIN, DHT_TYPE);
RTC_DS1307 rtc;

FirebaseData   fbdo;
FirebaseData   stream;
FirebaseAuth   auth;
FirebaseConfig config;

// ============================================================
// PATH FIREBASE
// ============================================================
String PATH_SENSOR   = "sensor_data";
String PATH_CONTROLS = "controls";
String PATH_HISTORY  = "history";

// ============================================================
// VARIABEL GLOBAL — SENSOR & AKTUATOR
// ============================================================
float temperature = 0, humidity = 0, ammoniaPPM = 0, thi = 0;
int   ammoniaRaw  = 0;    // nilai ADC mentah MQ (ditampilkan di layar, label "ADC")

bool fanState  = false;
bool pumpState = false;
int  fanSpeed  = 0;

// ============================================================
// VARIABEL GLOBAL — WAKTU
// ============================================================
int    currentHour = 0, currentMinute = 0, currentSecond = 0;
String currentDate = "";
bool   rtcOk      = false;                   // cache status RTC dari setup

// ============================================================
// VARIABEL GLOBAL — TIMING
// ============================================================
unsigned long lastSensorRead   = 0;
unsigned long lastFirebaseSend = 0;
unsigned long lastHistorySave  = 0;
unsigned long lastReconnect    = 0;
unsigned long lastFanCmd       = 0;
unsigned long lastPumpCmd      = 0;

// ============================================================
// VARIABEL GLOBAL — KONEKSI
// ============================================================
bool firebaseConnected = false;
bool wifiConnected     = false;
bool streamStarted     = false;
bool fbNeedsReconnect  = false;
int  firebaseErrors    = 0;

unsigned long fbBackoff   = FB_BACKOFF_MIN;
unsigned long lastFbRetry = 0;

// ============================================================
// VARIABEL GLOBAL — AUTO CLIMATE CONTROL
// ============================================================
// [v1.5] Boot dalam MANUAL. Setelah Firebase terhubung, nilai controls/auto_mode
//        dari Firebase yang dipakai (mode terakhir yang disimpan).
bool  autoMode     = false;
// FIX2 [KRITIS]: default disamakan dengan Table 2 di paper (THInormal=75, THIdanger=80)
float thiNormalMax = 75.0;
float thiDangerMax = 80.0;
// Histeresis:  fan ON di >= 75,  OFF di <= 73 (deadband 2)
//             pump ON di >= 80, OFF di <= 77 (deadband 3)

// ============================================================
// VARIABEL GLOBAL — LOGGING & INSTRUMENTASI
// ============================================================
bool  testMode   = false;                   // functional validation mode
int   packetSeq  = 0;                       // sequence number (FIX: global)
char  resetReasonStr[20] = "UNKNOWN";       // diisi di setup

// Connection tracking
static bool         wasWifiDown       = false;
static unsigned long lastWifiDisconnect = 0;
static int          disconnectCount    = 0;

// Sync log ring buffer
static int syncLogIdx = 0;

// Flag lintas-task (callback -> loop). TIDAK boleh Firebase di callback.
volatile bool f2eSyncPending = false;

// Guard snapshot awal stream & echo auto-control
bool          firstSnapshot = true;
volatile bool selfEchoFan   = false;
volatile bool selfEchoPump  = false;

// Guard history dari waktu kompilasi (baterai DS1307 mati)
bool rtcFromCompile = false;

// Flag update layar. Stream callback Firebase TIDAK menulis Serial2 langsung
// (bisa jalan di task lain) -> cukup set flag, loop() yang mengirim.
volatile bool nxRelayDirty  = true;
volatile bool nxStatusDirty = true;
bool          nxNeedFull    = true;   // full refresh (boot ESP32 / layar reboot)

// ============================================================
// FORWARD DECLARATIONS
// ============================================================
void setupFirebase();
void startControlStream();
void autoClimateControl();
void logTestResult(String feature, bool success, String detail = "");
void logSyncEvent(const char* direction);
void nextionUpdateDisplay(bool force = false);
void nextionUpdateSensor(bool force = false);
void nextionUpdateStatus(bool force = false);
void nextionUpdateBanner(bool force = false);
void nxTxt(const char *obj, const String &val, bool force = false);
void nxNum(const char *objAttr, long val, bool force = false);

// ============================================================
// LOGGING DENGAN TIMESTAMP
// ============================================================
String tstamp() {
  char b[12];
  sprintf(b, "[%02d:%02d:%02d] ", currentHour, currentMinute, currentSecond);
  return String(b);
}
void logMsg(const String &m) { Serial.println(tstamp() + m); }

// [v1.2-log P2] Health log tiap 10 detik
void logHealth() {
  Serial.printf("%s[HEALTH] up=%lu heap=%u min=%u largest=%u rssi=%d fan=%d pump=%d auto=%d thiN=%.1f thiD=%.1f T=%.2f H=%.1f THI=%.2f\n",
    tstamp().c_str(), millis() / 1000,
    (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMinFreeHeap(),
    (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT),
    (int)WiFi.RSSI(), (int)fanState, (int)pumpState, (int)autoMode,
    thiNormalMax, thiDangerMax, temperature, humidity, thi);
}

// ============================================================
// NEXTION SEND + CACHE
// Hanya mengirim kalau nilai berubah -> hemat UART 9600 baud.
// ============================================================
void nextionSend(const String &cmd) {
  Serial2.print(cmd);
  Serial2.write(0xFF); Serial2.write(0xFF); Serial2.write(0xFF);
}

#define NX_CACHE_MAX 48
struct NxCacheEntry { String key; String val; };
NxCacheEntry nxCache[NX_CACHE_MAX];
int nxCacheCount = 0;

void nxClearCache() {
  for (int i = 0; i < nxCacheCount; i++) { nxCache[i].key = ""; nxCache[i].val = ""; }
  nxCacheCount = 0;
}

// true = perlu dikirim (nilai baru / berubah / force)
bool nxChanged(const String &key, const String &val, bool force) {
  for (int i = 0; i < nxCacheCount; i++) {
    if (nxCache[i].key == key) {
      if (!force && nxCache[i].val == val) return false;
      nxCache[i].val = val;
      return true;
    }
  }
  if (nxCacheCount < NX_CACHE_MAX) {
    nxCache[nxCacheCount].key = key;
    nxCache[nxCacheCount].val = val;
    nxCacheCount++;
  }
  return true;
}

// obj = "page.objname", contoh: nxTxt("dash.t0", "29.4")
void nxTxt(const char *obj, const String &val, bool force) {
  String key = String(obj) + ".txt";
  if (!nxChanged(key, val, force)) return;
  String safe = val;
  safe.replace("\"", "'");               // tanda kutip merusak instruksi Nextion
  nextionSend(key + "=\"" + safe + "\"");
}

// objAttr = "page.objname.attr", contoh: nxNum("ctrl.bt0.val", 1)
void nxNum(const char *objAttr, long val, bool force) {
  String v = String(val);
  if (!nxChanged(String(objAttr), v, force)) return;
  nextionSend(String(objAttr) + "=" + v);
}

// ============================================================
// INSTRUMENTASI — TEST LOG (Eksperimen 1)
// Hanya aktif saat testMode = true (dari Flutter). Rate-limit 1x/detik.
// ============================================================
void logTestResult(String feature, bool success, String detail) {
  if (!testMode || !firebaseConnected) return;

  static unsigned long lastTestLog = 0;
  if (millis() - lastTestLog < 1000) return;
  lastTestLog = millis();

  FirebaseJson t;
  t.set("feature", feature);
  t.set("result", success);
  if (detail.length() > 0) t.set("detail", detail);
  t.set("epoch", (int)time(nullptr));
  Firebase.RTDB.push(&fbdo, "test_log", &t);
}

// ============================================================
// INSTRUMENTASI — SYNC LOG (Eksperimen 5)
// [v1.2-log P3] Ring buffer 200 entry. Path: /sync_log2/0 .. /sync_log2/199 (epoch + ms)
// direction: "f2e" = Flutter→ESP32, "n2e" = Nextion→ESP32
// CATATAN: latency antar interface mencakup clock skew — aproksimasi.
// ============================================================
void logSyncEvent(const char* direction) {
  if (!firebaseConnected) return;

  String path = "sync_log2/" + String(syncLogIdx % 200);
  struct timeval tv; gettimeofday(&tv, nullptr);
  FirebaseJson sl;
  sl.set("dir", direction);
  sl.set("epoch", (int)tv.tv_sec);
  sl.set("ms", (int)(tv.tv_usec / 1000));
  sl.set("uptime_ms", (unsigned long)millis());
  STAGE(7);
  Firebase.RTDB.setJSON(&fbdo, path, &sl);
  syncLogIdx++;
}

// ============================================================
// NEXTION — UPDATE TAMPILAN (HMI PITIK V1.2, NX4827T043)
// Semua fungsi di bawah HANYA dipanggil dari loop() (bukan dari stream callback).
// ============================================================
int thiLevel() {                     // 0=normal, 1=warning (fan), 2=danger (pump)
  if (thi >= thiDangerMax) return 2;
  if (thi >= thiNormalMax) return 1;
  return 0;
}

String fmtUptime(unsigned long s) {
  unsigned long d = s / 86400UL, h = (s % 86400UL) / 3600UL, m = (s % 3600UL) / 60UL;
  char b[24];
  if (d)      snprintf(b, sizeof(b), "%lud %luh", d, h);
  else if (h) snprintf(b, sizeof(b), "%luh %lum", h, m);
  else        snprintf(b, sizeof(b), "%lum", m);
  return String(b);
}

// Banner status di page dash: warna + teks ikut level THI & relay
void nextionUpdateBanner(bool force) {
  static const char *lvlName[]  = {"NORMAL", "WARNING", "DANGER"};
  static const long  lvlColor[] = {NX_BG_NORMAL, NX_BG_WARNING, NX_BG_DANGER};
  int lvl = thiLevel();
  const char *act = (fanState && pumpState) ? "fan + pump ON"
                  : pumpState               ? "pump ON"
                  : fanState                ? "fan ON"
                  :                           "standby";
  String txt = String(" ") + lvlName[lvl] + " - " + act;
  if (!autoMode) txt += " (manual)";
  nxNum("dash.tStat.bco", lvlColor[lvl], force);
  nxNum("dash.tThi.bco",  lvlColor[lvl], force);
  nxTxt("dash.tStat", txt, force);
}

// Status relay & mode -> page ctrl (+ ringkasan di page set)
void nextionUpdateDisplay(bool force) {
  nxNum("ctrl.bt0.val", fanState ? 1 : 0, force);
  nxTxt("ctrl.bt0", fanState ? "FAN\\rON" : "FAN\\rOFF", force);      // "\r" = baris baru di Nextion
  nxNum("ctrl.bt1.val", pumpState ? 1 : 0, force);
  nxTxt("ctrl.bt1", pumpState ? "PUMP\\rON" : "PUMP\\rOFF", force);

  nxNum("ctrl.tMode.pco", autoMode ? 62950 : 65535, force);     // kuning = AUTO, putih = MANUAL
  nxTxt("ctrl.tMode",  autoMode ? "Mode: AUTO  (tap to switch)" : "Mode: MANUAL  (tap to switch)", force);
  nxTxt("set.tMode2",  autoMode ? "Auto" : "Manual", force);

  nextionUpdateBanner(force);
}

// Data sensor -> page dash
void nextionUpdateSensor(bool force) {
  nxTxt("dash.t0",   String(temperature, 1), force);
  nxTxt("dash.h0",   String((int)round(humidity)), force);
  nxTxt("dash.thi0", String(thi, 1), force);
  nxTxt("dash.nh3",  String(ammoniaRaw), force);              // ADC mentah (layar: "ADC")
  nxTxt("dash.tThi", "THI " + String(thi, 1) + " ", force);
  nextionUpdateBanner(force);
}

// Header (WiFi + jam) di 3 page, dan isi page set
void nextionUpdateStatus(bool force) {
  static const char *pages[] = {"dash", "set", "ctrl"};

  String wifiTxt = wifiConnected ? "Online" : "Offline";
  long   wifiCol = wifiConnected ? NX_TXT_GREEN : NX_TXT_RED;
  String jam = "--:--";
  if (currentDate.length() == 10) {
    char b[6];
    snprintf(b, sizeof(b), "%02d:%02d", currentHour, currentMinute);
    jam = b;
  }
  for (int i = 0; i < 3; i++) {
    String p = pages[i];
    nxNum((p + ".tWifi.pco").c_str(), wifiCol, force);
    nxTxt((p + ".tWifi").c_str(), wifiTxt, force);
    nxTxt((p + ".tJam").c_str(),  jam, force);
  }

  // page set — Threshold
  nxTxt("set.tTn", String(thiNormalMax, 1), force);
  nxTxt("set.tTd", String(thiDangerMax, 1), force);
  // page set — Network
  String ssid = wifiConnected ? WiFi.SSID() : String("-");
  if (ssid.length() > 20) ssid = ssid.substring(0, 20);
  nxTxt("set.tSsid",  ssid, force);
  nxTxt("set.tIp",    wifiConnected ? WiFi.localIP().toString() : String("0.0.0.0"), force);
  nxTxt("set.tCloud", firebaseConnected ? "Connected" : "Disconnected", force);
  // page set — Device
  nxTxt("set.tFw",  FW_VERSION, force);
  nxTxt("set.tDev", DEVICE_ID, force);
  nxTxt("set.tUp", fmtUptime(millis() / 1000UL), force);
}

void nextionFullRefresh() {
  nxClearCache();                 // paksa semua nilai terkirim ulang
  nextionSend("bkcmd=0");         // matikan balasan sukses/error dari layar
  nextionUpdateSensor();
  nextionUpdateDisplay();
  nextionUpdateStatus();
  logMsg("[Nextion] full refresh");
}

// Dipanggil tiap iterasi loop()
void nextionService() {
  static unsigned long lastStatus = 0, lastFull = 0;
  unsigned long now = millis();

  if (nxNeedFull || now - lastFull >= NX_FULL_REFRESH_MS) {
    nxNeedFull = false;
    lastFull = lastStatus = now;
    nxRelayDirty = false;
    nxStatusDirty = false;
    nextionFullRefresh();
    return;
  }
  if (nxRelayDirty) {
    nxRelayDirty = false;
    nextionUpdateDisplay();
  }
  if (nxStatusDirty || now - lastStatus >= NX_STATUS_INTERVAL) {
    nxStatusDirty = false;
    lastStatus = now;
    nextionUpdateStatus();
  }
}

// ============================================================
// APPLY RELAY (hardware saja, TANPA echo Firebase)
// dipakai oleh stream callback
// ============================================================
void applyFan(bool v) {
  fanState = v;
  fanSpeed = v ? 100 : 0;
  digitalWrite(RELAY_FAN, v ? LOW : HIGH);
}
void applyPump(bool v) {
  pumpState = v;
  digitalWrite(RELAY_PUMP, v ? LOW : HIGH);
}

void setFanSpeed(int pct) {
  pct = constrain(pct, 0, 100);
  fanSpeed = pct;
  fanState = (pct > 0);
  digitalWrite(RELAY_FAN, fanState ? LOW : HIGH);
}

// ============================================================
// SET RELAY (hardware + echo ke Firebase + update Nextion)
// dipakai oleh tombol Nextion lokal & autoClimateControl
// ============================================================
void setFan(bool state) {
  applyFan(state);
  logMsg("[Fan] " + String(state ? "ON" : "OFF"));
  nxRelayDirty = true;            // layar di-update oleh nextionService() di loop
  logTestResult("fan_control", true, state ? "on" : "off");

  // selfEcho di LUAR guard — tangani kasus offline (auto-control sebelum WiFi ready)
  selfEchoFan = true;
  if (firebaseConnected) {
    STAGE(5);
    Firebase.RTDB.setBool(&fbdo, PATH_CONTROLS + "/fan", state);
    Firebase.RTDB.setInt(&fbdo,  PATH_CONTROLS + "/fan_speed", fanSpeed);
  }
}
void setPump(bool state) {
  applyPump(state);
  logMsg("[Pump] " + String(state ? "ON" : "OFF"));
  nxRelayDirty = true;
  logTestResult("pump_control", true, state ? "on" : "off");

  selfEchoPump = true;
  if (firebaseConnected) {
    STAGE(5);
    Firebase.RTDB.setBool(&fbdo, PATH_CONTROLS + "/pump", state);
  }
}

// ============================================================
// NEXTION — BACA COMMAND (single char dari HMI PITIK V1.2)
// 1=FAN ON  2=FAN OFF  3=PUMP ON  4=PUMP OFF  6=TOGGLE AUTO/MANUAL
// 0x88 = layar baru nyala/reboot -> kirim ulang semua nilai
// Kalau perintah ditolak (cooldown) atau relay sudah di status itu, tombol
// dual-state di layar dikembalikan ke status relay sebenarnya.
// ============================================================
void nxRejectCommand(const char *why) {
  logMsg(String("[Nextion] command rejected: ") + why);
  nextionUpdateDisplay(true);
}

void handleNextionFan(bool want, unsigned long now) {
  if (now - lastFanCmd < COOLDOWN)       { nxRejectCommand("cooldown (fan)");  return; }
  if (want == fanState)                  { nextionUpdateDisplay(true);         return; }
  lastFanCmd = now;
  setFan(want);
  logSyncEvent("n2e");
}

void handleNextionPump(bool want, unsigned long now) {
  if (now - lastPumpCmd < COOLDOWN)      { nxRejectCommand("cooldown (pump)");  return; }
  if (want == pumpState)                 { nextionUpdateDisplay(true);          return; }
  lastPumpCmd = now;
  setPump(want);
  logSyncEvent("n2e");
}

// [v1.5] Tap bar "Mode" di page Control -> AUTO <-> MANUAL, lalu disimpan ke Firebase
//        (controls/auto_mode) supaya aplikasi Flutter ikut sinkron.
void handleNextionModeToggle(unsigned long now) {
  static unsigned long lastModeCmd = 0;
  if (now - lastModeCmd < MODE_TOGGLE_COOLDOWN) return;
  lastModeCmd = now;

  autoMode = !autoMode;
  logMsg(String("[Mode] ") + (autoMode ? "AUTO" : "MANUAL") + " (from Nextion)");
  nxRelayDirty = true;

  if (firebaseConnected) {
    STAGE(5);
    Firebase.RTDB.setBool(&fbdo, PATH_CONTROLS + "/auto_mode", autoMode);
  } else {
    logMsg("[Mode] Firebase offline - mode only changed locally");
  }
}

void processNextionByte(uint8_t c, unsigned long now) {
  switch (c) {
    case '1': handleNextionFan(true,   now); break;
    case '2': handleNextionFan(false,  now); break;
    case '3': handleNextionPump(true,  now); break;
    case '4': handleNextionPump(false, now); break;
    case '6': handleNextionModeToggle(now);  break;
    default: break;
  }
}

// [v1.6] Tombol HMI mengirim TEPAT 1 byte (prints "x",1). Byte yang datang
// beruntun (burst) bukan tap: bisa echo/crosstalk dari TX ESP32 kalau kabel
// TX layar -> GPIO16 longgar, atau noise. Burst dibuang (kecuali pesan Ready 0x88),
// supaya tidak ada perintah palsu yang memicu Firebase berantai sampai WDT reset.
void finishNextionBurst(uint8_t firstByte, uint16_t len, bool sawReady) {
  static unsigned long lastNoiseLog = 0;
  static uint32_t noiseBytes = 0;

  if (sawReady) {                      // 88 FF FF FF = layar baru nyala/reset
    nxNeedFull = true;
    logMsg("[Nextion] display ready -> full refresh");
    return;
  }
  if (len == 1) {
    processNextionByte(firstByte, millis());
    return;
  }
  noiseBytes += len;
  if (millis() - lastNoiseLog >= 5000) {
    lastNoiseLog = millis();
    logMsg("[Nextion] RX noise/echo diabaikan: " + String(noiseBytes) +
           " byte. Cek kabel TX layar -> GPIO16 dan GND bersama.");
    noiseBytes = 0;
  }
}

void readNextionCommands() {
  static bool          pending   = false;
  static uint8_t       firstByte = 0;
  static uint16_t      burstLen  = 0;
  static bool          sawReady  = false;
  static unsigned long lastRx    = 0;

  while (Serial2.available()) {
    uint8_t c = Serial2.read();
    unsigned long now = millis();

    if (pending && now - lastRx >= NX_RX_GAP_MS) {   // jeda cukup -> burst sebelumnya selesai
      pending = false;
      finishNextionBurst(firstByte, burstLen, sawReady);
    }
    if (!pending) { pending = true; burstLen = 0; sawReady = false; firstByte = c; }
    if (burstLen < 0xFFFF) burstLen++;
    if (c == 0x88) sawReady = true;
    lastRx = now;
  }

  if (pending && millis() - lastRx >= NX_RX_GAP_MS) {
    pending = false;
    finishNextionBurst(firstByte, burstLen, sawReady);
  }
}

// ============================================================
// STREAM /controls (real-time, bukan polling)
// ============================================================
void streamCallback(FirebaseStream data) {
  String path = data.dataPath();
  Serial.printf("%s[STREAM] path=%s\n", tstamp().c_str(), path.c_str());   // [v1.2-log P5]

  if (path == "/") {
    bool isFirst = firstSnapshot;
    firstSnapshot = false;

    FirebaseJson &j = data.jsonObject();
    FirebaseJsonData d;
    // Fan/Pump — applyFan selalu jalan (idempoten), f2eSyncPending hanya kalau bukan first snapshot + bukan echo
    if (j.get(d, "fan")  && d.success) {
      applyFan(d.to<bool>());
      nxRelayDirty = true;     // layar di-update di loop (callback tidak menulis Serial2)
      if (!isFirst) { if (selfEchoFan) selfEchoFan = false; else f2eSyncPending = true; }
    }
    if (j.get(d, "pump") && d.success) {
      applyPump(d.to<bool>());
      nxRelayDirty = true;     // layar di-update di loop (callback tidak menulis Serial2)
      if (!isFirst) { if (selfEchoPump) selfEchoPump = false; else f2eSyncPending = true; }
    }
    if (j.get(d, "auto_mode")  && d.success) autoMode     = d.to<bool>();
    if (j.get(d, "thi_normal") && d.success) thiNormalMax = d.to<float>();
    if (j.get(d, "thi_danger") && d.success) thiDangerMax = d.to<float>();
    if (j.get(d, "test_mode")  && d.success) testMode     = d.to<bool>();
    nxRelayDirty  = true;    // mode / banner
    nxStatusDirty = true;    // threshold di page set
    Serial.printf("%s[STREAM] snapshot fan=%d auto=%d thiN=%.1f thiD=%.1f\n",
      tstamp().c_str(), (int)fanState, (int)autoMode, thiNormalMax, thiDangerMax);   // [v1.2-log P5]
    return;
  }

  String key = path.substring(1);
  // Fan/Pump: applyFan SELALU (idempoten), sync log difilter selfEcho flag
  // fan_speed ditulis oleh setFan() tapi TIDAK diparse sebagai perintah (abaikan)
  if (key == "fan") {
    applyFan(data.boolData());
    nxRelayDirty = true;     // layar di-update di loop (callback tidak menulis Serial2)
    if (selfEchoFan) selfEchoFan = false;
    else             f2eSyncPending = true;
  }
  else if (key == "pump") {
    applyPump(data.boolData());
    nxRelayDirty = true;     // layar di-update di loop (callback tidak menulis Serial2)
    if (selfEchoPump) selfEchoPump = false;
    else              f2eSyncPending = true;
  }
  else if (key == "auto_mode")  { autoMode     = data.boolData();  nxRelayDirty = true; }
  else if (key == "thi_normal") { thiNormalMax = data.floatData(); nxStatusDirty = true; nxRelayDirty = true; }
  else if (key == "thi_danger") { thiDangerMax = data.floatData(); nxStatusDirty = true; nxRelayDirty = true; }
  else if (key == "test_mode")  testMode     = data.boolData();
  // fan_speed & fan_sent_at & key tak dikenal: diabaikan (no catch-all)
}

void streamTimeoutCallback(bool timeout) {
  if (timeout) logMsg("[Stream] timeout, auto-resume...");
  if (!stream.httpConnected())
    logMsg("[Stream] err: " + stream.errorReason());
}

void startControlStream() {
  stream.setBSSLBufferSize(2048, 1024);
  firstSnapshot = true;  // SEBELUM beginStream + setStreamCallback (event bisa tiba cepat)
  if (!Firebase.RTDB.beginStream(&stream, PATH_CONTROLS))
    logMsg("[Stream] begin error: " + stream.errorReason());
  Firebase.RTDB.setStreamCallback(&stream, streamCallback, streamTimeoutCallback);
  streamStarted = true;
  logMsg("[Stream] listening on /controls");
}

// ============================================================
// SENSOR
// ============================================================
void readSensors() {
  float t = dht.readTemperature();
  float h = dht.readHumidity();

  if (!isnan(t) && !isnan(h)) {
    temperature = t;
    humidity    = h;
    // FIX1 [KRITIS]: formula THI disamakan dengan Eq. 1 di paper:
    // THI = (1.8T + 32) - [(0.55 - 0.0055*RH)(1.8T - 26)]
    thi = (1.8 * temperature + 32) - ((0.55 - 0.0055 * humidity) * (1.8 * temperature - 26));
    logTestResult("dht22_read", true);
  } else {
    logMsg("[Sensor] DHT gagal baca!");
    logTestResult("dht22_read", false, "NaN");
  }

  int raw = analogRead(MQ135_PIN);
  ammoniaRaw = raw;                       // ditampilkan mentah di layar (label "ADC")
  if (raw < 10) {
    ammoniaPPM = 0.0;
  } else {
    ammoniaPPM = constrain(map(raw, 0, 4095, 0, 100), 0, 100);
  }

  // Update Nextion dengan data sensor terbaru
  nextionUpdateSensor();

  char buf[80];
  snprintf(buf, sizeof(buf), "[Sensor] T=%.1f H=%.0f NH3=%.0f THI=%.1f",
           temperature, humidity, ammoniaPPM, thi);
  logMsg(String(buf));
}

// ============================================================
// FIREBASE — KIRIM HANYA SAAT BERUBAH (smart send)
// ============================================================
void sendSensorData() {
  static float lastT = -100, lastH = -100, lastA = -100;
  static unsigned long lastForce = 0;
  unsigned long now = millis();

  bool changed = fabs(temperature - lastT) >= 0.3 ||
                 fabs(humidity    - lastH) >= 1.0 ||
                 fabs(ammoniaPPM  - lastA) >= 1.0;
  bool keepAlive = now - lastForce >= 30000;
  if (!changed && !keepAlive) return;

  int ep = (int)time(nullptr);

  FirebaseJson json;
  json.set("temperature", round(temperature * 10) / 10.0);
  json.set("humidity",    round(humidity));
  json.set("ammonia",     round(ammoniaPPM));
  json.set("thi",         round(thi * 10) / 10.0);
  json.set("relay_fan",   fanState);
  json.set("relay_pump",  pumpState);
  json.set("online",      true);
  json.set("timestamp",   ep > 1700000000L ? ep : 0);
  json.set("hour",        currentHour);
  json.set("minute",      currentMinute);
  json.set("device_id",   DEVICE_ID);
  json.set("seq",         packetSeq++);

  if (Firebase.RTDB.updateNode(&fbdo, PATH_SENSOR, &json)) {
    logMsg("[Firebase] Data sent OK (seq=" + String(packetSeq - 1) + ")");
    lastT = temperature; lastH = humidity; lastA = ammoniaPPM; lastForce = now;
    firebaseErrors = 0;
    logTestResult("firebase_send", true);
  } else {
    firebaseErrors++;
    logMsg("[Firebase] FAILED: " + fbdo.errorReason());
    logTestResult("firebase_send", false, fbdo.errorReason());
    if (firebaseErrors > 10) { fbNeedsReconnect = true; firebaseErrors = 0; }
  }
}

// ============================================================
// HISTORY — SAVE + VALIDASI
// ============================================================
void saveHistory() {
  if (currentDate.length() == 0) return;

  // Validasi format date & range hour/minute
  if (currentDate.length() != 10 || currentDate[4] != '-' ||
      currentHour > 23 || currentMinute > 59 ||
      currentHour < 0  || currentMinute < 0) {
    logMsg("[History] REJECTED: invalid date/time (h=" +
           String(currentHour) + " m=" + String(currentMinute) + ")");
    return;
  }

  // Validasi epoch sudah sync (tidak menerima waktu compile-time / DS1307 belum diset)
  int ep = (int)time(nullptr);
  if (ep < 1700000000L) {
    logMsg("[History] REJECTED: clock not valid (epoch=" + String(ep) + ")");
    return;
  }

  // Guard: waktu dari compile time (baterai DS1307 mati + WiFi gagal)
  if (rtcFromCompile && !wifiConnected) {
    logMsg("[History] REJECTED: RTC from compile time, no NTP yet");
    return;
  }

  String timeKey = (currentHour   < 10 ? "0" : "") + String(currentHour)   + ":"
                 + (currentMinute < 10 ? "0" : "") + String(currentMinute);
  String path = PATH_HISTORY + "/" + currentDate + "/" + timeKey;

  FirebaseJson json;
  json.set("t",   round(temperature * 10) / 10.0);
  json.set("h",   round(humidity));
  json.set("a",   round(ammoniaPPM));
  json.set("thi", round(thi * 10) / 10.0);
  json.set("f",   fanState  ? 1 : 0);
  json.set("p",   pumpState ? 1 : 0);
  json.set("ts",  ep > 1700000000L ? ep : 0);

  if (Firebase.RTDB.setJSON(&fbdo, path, &json))
    logMsg("[History] Saved: " + path);
}

// ============================================================
// FIREBASE SETUP
// ============================================================
void setupFirebase() {
  logMsg("[Firebase] Setting up...");
  config.database_url           = FIREBASE_HOST;
  config.api_key                = FIREBASE_API_KEY;
  auth.user.email               = "";
  auth.user.password            = "";
  config.signer.test_mode       = true;
  config.token_status_callback  = tokenStatusCallback;
  config.timeout.serverResponse = 10 * 1000;

  Firebase.reconnectNetwork(true);
  fbdo.setBSSLBufferSize(2048, 1024);
  Firebase.begin(&config, &auth);
  delay(2000);

  if (Firebase.ready()) {
    firebaseConnected = true;
    fbNeedsReconnect  = false;
    firebaseErrors    = 0;
    logMsg("[Firebase] CONNECTED!");

    Firebase.RTDB.setBool(&fbdo, PATH_SENSOR + "/online", true);
    // onDisconnectSetBool dihapus: tidak tersedia di versi library ini,
    // dan tidak dipakai oleh eksperimen manapun (E1-E6) — aman dihapus.

    // Boot log — catat penyebab restart
    {
      FirebaseJson bootLog;
      bootLog.set("reset_reason", resetReasonStr);
      bootLog.set("boot_epoch", (int)time(nullptr));
      bootLog.set("last_stage", (int)bootLastStage);        // [v1.2-log P7]  99 = power-on (n/a)
      bootLog.set("uptime_s", (long)(millis() / 1000));
      bootLog.set("fw", FW_VERSION);
      Firebase.RTDB.push(&fbdo, "system_log", &bootLog);
      logMsg("[System] Boot logged: " + String(resetReasonStr));
    }

    if (!streamStarted) startControlStream();
  } else {
    firebaseConnected = false;
    logMsg("[Firebase] Failed, will retry...");
  }
}

// ============================================================
// AUTO CLIMATE CONTROL — BERBASIS THI + HISTERESIS
// ============================================================
void autoClimateControl() {
  if (!autoMode) {
    static unsigned long lastSkipLog = 0;   // [v1.2-log P6]
    if (millis() - lastSkipLog >= 5000) { lastSkipLog = millis(); logMsg("[AUTO-CHK] autoMode=OFF skip"); }
    return;
  }

  static unsigned long lastAutoCheck = 0;
  if (millis() - lastAutoCheck < AUTO_CHECK_INTERVAL) return;
  lastAutoCheck = millis();

  // Histeresis mencegah relay flapping
  float fanOn   = thiNormalMax;
  float fanOff  = thiNormalMax - 2.0;
  float pumpOn  = thiDangerMax;
  float pumpOff = thiDangerMax - 3.0;

  bool newFan, newPump;
  if (fanState)   newFan  = !(thi <= fanOff);
  else            newFan  =  (thi >= fanOn);
  if (pumpState)  newPump = !(thi <= pumpOff);
  else            newPump =  (thi >= pumpOn);

  // [v1.2-log P6] Threshold yang benar-benar berlaku, tiap 5 detik
  Serial.printf("%s[AUTO-CHK] THI=%.2f fan=%d pump=%d fanOn=%.1f fanOff=%.1f pumpOn=%.1f pumpOff=%.1f -> fan=%d pump=%d\n",
    tstamp().c_str(), thi, (int)fanState, (int)pumpState, fanOn, fanOff, pumpOn, pumpOff, (int)newFan, (int)newPump);

  bool fanChanged  = (newFan  != fanState);
  bool pumpChanged = (newPump != pumpState);

  if (fanChanged) {
    if (newFan) {
      setFan(true);
      logMsg("[AUTO] THI=" + String(thi, 1) + " >= " + String(fanOn, 1) + " -> Fan ON");
    } else {
      setFan(false);
      logMsg("[AUTO] THI=" + String(thi, 1) + " <= " + String(fanOff, 1) + " -> Fan OFF");
    }
  }
  if (pumpChanged) {
    if (newPump) {
      setPump(true);
      logMsg("[AUTO] THI=" + String(thi, 1) + " >= " + String(pumpOn, 1) + " -> Pump ON");
    } else {
      setPump(false);
      logMsg("[AUTO] THI=" + String(thi, 1) + " <= " + String(pumpOff, 1) + " -> Pump OFF");
    }
  }

  // Log ke Firebase hanya saat transisi (hemat kuota)
  if (firebaseConnected && (fanChanged || pumpChanged)) {
    const char* event;
    if      (newFan && newPump) event = "fan_pump_on";
    else if (newFan)            event = "fan_on";
    else if (newPump)           event = "pump_on";
    else                        event = "all_off";

    FirebaseJson ctrlLog;
    ctrlLog.set("event", event);
    ctrlLog.set("thi", round(thi * 10) / 10.0);
    ctrlLog.set("fan", newFan);
    ctrlLog.set("pump", newPump);
    ctrlLog.set("epoch", (int)time(nullptr));
    STAGE(6);
    Firebase.RTDB.push(&fbdo, "control_log", &ctrlLog);
  }
}

// ============================================================
// WIFI
// ============================================================
void connectWiFi() {
  Serial.print("[WiFi] Connecting...");
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  int attempts = 0;
  while (WiFi.status() != WL_CONNECTED && attempts < 30) {
    delay(500); Serial.print("."); attempts++;
  }
  if (WiFi.status() == WL_CONNECTED) {
    wifiConnected = true;
    Serial.println("\n[WiFi] Connected! IP: " + WiFi.localIP().toString());
  } else {
    wifiConnected = false;
    Serial.println("\n[WiFi] GAGAL! Lanjut tanpa WiFi.");
  }
}

// ============================================================
// WAKTU — NTP PRIMARY + RTC FALLBACK
// ============================================================
// getLocalTime(&timeinfo, 10) -> timeout 10ms (tidak blocking loop)
// Fallback ke DS1307 kalau NTP gagal
// rtc.begin() hanya dipanggil sekali di setup (cache rtcOk)
void updateTime() {
  struct tm timeinfo;
  if (getLocalTime(&timeinfo, 10)) {
    currentHour   = timeinfo.tm_hour;
    currentMinute = timeinfo.tm_min;
    currentSecond = timeinfo.tm_sec;
    char buf[11];
    sprintf(buf, "%04d-%02d-%02d",
            timeinfo.tm_year + 1900, timeinfo.tm_mon + 1, timeinfo.tm_mday);
    currentDate = String(buf);
    return;
  }

  // Fallback: DS1307 saat WiFi offline
  if (rtcOk) {
    DateTime now = rtc.now();
    currentHour   = now.hour();
    currentMinute = now.minute();
    currentSecond = now.second();
    char buf[11];
    sprintf(buf, "%04d-%02d-%02d", now.year(), now.month(), now.day());
    currentDate = String(buf);
  }
}

// ============================================================
// SETUP
// ============================================================
void setup() {
  Serial.begin(115200);
  Serial.println("\n================================");
  Serial.println(" SmartQuail Paper " FW_VERSION);
  Serial.println(" Device: " + String(DEVICE_ID));
  Serial.printf(" Core: ESP32 Arduino %d.%d.%d (Firebase_ESP_Client)\n",
                ESP_ARDUINO_VERSION_MAJOR, ESP_ARDUINO_VERSION_MINOR, ESP_ARDUINO_VERSION_PATCH);
  Serial.println("================================\n");

  // --- Deteksi penyebab restart (Eksperimen 6) ---
  {
    esp_reset_reason_t reason = esp_reset_reason();
    switch (reason) {
      case ESP_RST_POWERON:  strcpy(resetReasonStr, "POWER_ON");      break;
      case ESP_RST_SW:       strcpy(resetReasonStr, "SOFTWARE");      break;
      case ESP_RST_PANIC:    strcpy(resetReasonStr, "PANIC");         break;
      case ESP_RST_TASK_WDT: strcpy(resetReasonStr, "TASK_WDT");      break;
      case ESP_RST_INT_WDT:  strcpy(resetReasonStr, "INT_WDT");       break;
      case ESP_RST_WDT:      strcpy(resetReasonStr, "WDT");           break;
      case ESP_RST_DEEPSLEEP:strcpy(resetReasonStr, "DEEPSLEEP");     break;
      case ESP_RST_BROWNOUT: strcpy(resetReasonStr, "BROWNOUT");      break;
      case ESP_RST_SDIO:     strcpy(resetReasonStr, "SDIO");          break;
      default:               strcpy(resetReasonStr, "UNKNOWN");        break;
    }
    Serial.printf("[BOOT] Reset reason: %s\n", resetReasonStr);

    // [v1.2-log P8] lastStage hanya valid kalau BUKAN power-on (RTC_NOINIT = sampah saat power-on)
    bootLastStage = (reason == ESP_RST_POWERON) ? 99 : lastStage;
    lastStage = 0;
    Serial.printf("[BOOT] lastStage sebelum reset: %u (99 = power-on, n/a)\n", (unsigned)bootLastStage);
  }

  // --- Relay init ---
  pinMode(RELAY_FAN,  OUTPUT);
  pinMode(RELAY_PUMP, OUTPUT);
  applyFan(false);
  applyPump(false);

  // --- DHT ---
  dht.begin();
  Serial.println("[DHT] Init, warmup 2s...");
  delay(2000);

  // --- Nextion ---
  Serial2.setTxBufferSize(1024);   // full refresh (~1 KB) tidak memblokir loop
  Serial2.begin(NEXTION_BAUD, SERIAL_8N1, NEXTION_RX, NEXTION_TX);
  gpio_pullup_en((gpio_num_t)NEXTION_RX);   // [v1.6] RX tidak "menggantung" kalau kabel layar lepas
  delay(500);
  while (Serial2.available()) Serial2.read();
  nextionSend("");                 // bersihkan buffer instruksi di layar
  nextionSend("bkcmd=0");          // tanpa balasan sukses/error
  nextionSend("page 0");           // mulai dari Dashboard
  Serial.println("[Nextion] Ready (HMI PITIK V1.2, NX4827T043)");

  // --- RTC (cache status, seed jam sistem) ---
  Wire.begin();
  rtcOk = rtc.begin();
  if (rtcOk) {
    Serial.println("[RTC] OK");
    if (!rtc.isrunning()) {
      rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));
      rtcFromCompile = true;
      Serial.println("[RTC] Adjusted to compile time (sementara)");
    }
    // Seed jam sistem dari DS1307 → bikin time(nullptr) langsung waras
    // DS1307 menyimpan WIB, konversi ke UTC: kurangi 7 jam
    DateTime n = rtc.now();
    struct timeval tv;
    tv.tv_sec  = n.unixtime() - (7L * 3600);
    tv.tv_usec = 0;
    settimeofday(&tv, nullptr);
    logMsg("[TIME] Seeded from RTC (UTC epoch=" + String(tv.tv_sec) + ")");
  } else {
    Serial.println("[RTC] Not found — relying on NTP only");
  }
  updateTime();

  // --- WiFi ---
  connectWiFi();

  // --- NTP (sumber waktu utama, mengoreksi seed RTC) ---
  if (wifiConnected) {
    configTime(7 * 3600, 0, "pool.ntp.org", "time.nist.gov");
    int ntpRetry = 0;
    struct tm timeinfo;
    while (!getLocalTime(&timeinfo) && ntpRetry < 10) {
      delay(1000); ntpRetry++;
    }
    if (ntpRetry < 10) {
      rtcFromCompile = false;
      Serial.println("[NTP] Synced");
      // Sinkronkan DS1307 dari NTP
      if (rtcOk) {
        rtc.adjust(DateTime(
          timeinfo.tm_year + 1900, timeinfo.tm_mon + 1, timeinfo.tm_mday,
          timeinfo.tm_hour, timeinfo.tm_min, timeinfo.tm_sec));
      }
      updateTime();
    } else {
      logMsg("[NTP] GAGAL sync — using RTC fallback until WiFi stable");
    }
  } else {
    logMsg("[TIME] WiFi failed — using RTC fallback only");
  }

  // --- Firebase ---
  setupFirebase();

  // --- Watchdog ---
#ifdef WDT_CORE3
  esp_task_wdt_config_t wdtCfg = {
    .timeout_ms     = WDT_TIMEOUT_S * 1000,
    .idle_core_mask = 0,
    .trigger_panic  = true
  };
  // [v1.6] Core 3.x sudah meng-init TWDT (default 5 s) -> init lagi gagal
  //        ("TWDT already initialized"). Pakai reconfigure supaya 10 s benar berlaku.
  if (esp_task_wdt_reconfigure(&wdtCfg) != ESP_OK) esp_task_wdt_init(&wdtCfg);
#else
  esp_task_wdt_init(WDT_TIMEOUT_S, true);
#endif
  esp_task_wdt_add(NULL);
  logMsg("[WDT] Watchdog aktif (" + String(WDT_TIMEOUT_S) + "s)");

  logMsg("[SYSTEM] SmartQuail Paper " FW_VERSION " Ready!");
  Serial.println("Nextion: 1=FAN ON 2=FAN OFF 3=PUMP ON 4=PUMP OFF 6=TOGGLE MODE\n");
  Serial.println("autoMode=" + String(autoMode ? "ON" : "OFF") +
                 " thiNormal=" + String(thiNormalMax, 0) +
                 " thiDanger=" + String(thiDangerMax, 0) + "\n");
}

// ============================================================
// LOOP
// ============================================================
void loop() {
  unsigned long now = millis();
  unsigned long loopT0 = now;   // [v1.2-log P9]

  // --- WiFi check + connection tracking (Eksperimen 4) ---
  if (WiFi.status() != WL_CONNECTED) {
    if (!wasWifiDown) {
      wasWifiDown = true;
      lastWifiDisconnect = now;
      disconnectCount++;
      logMsg("[WIFI] DOWN (count=" + String(disconnectCount) + ")");
    }
    wifiConnected = false;
    if (now - lastReconnect > RECONNECT_INTERVAL) {
      lastReconnect = now;
      WiFi.reconnect();
    }
  } else {
    if (wasWifiDown) {
      wasWifiDown = false;
      unsigned long downtime = (now - lastWifiDisconnect) / 1000;
      logMsg("[WIFI] UP after " + String(downtime) + "s");

      // Update status koneksi ke Firebase
      if (firebaseConnected) {
        FirebaseJson cs;
        cs.set("status", "reconnected");
        cs.set("downtime_s", (int)downtime);
        cs.set("disconnect_count", disconnectCount);
        cs.set("epoch", (int)time(nullptr));
        cs.set("wifi_rssi", WiFi.RSSI());
        Firebase.RTDB.push(&fbdo, "connection_log", &cs);   // [v1.2-log P9] riwayat tidak ditimpa
      }
    }
    wifiConnected = true;
  }

  // --- Sensor ---
  if (now - lastSensorRead >= SENSOR_INTERVAL) {
    lastSensorRead = now;
    readSensors();
  }

  // --- Nextion button ---
  readNextionCommands();

  // --- Sync log deferred (Eksperimen 5) ---
  // Firebase call di streamCallback berbahaya (race condition dg loop).
  // Callback hanya set flag, eksekusi Firebase di sini.
  if (f2eSyncPending) {
    f2eSyncPending = false;
    logSyncEvent("f2e");
  }

  // --- Auto Climate Control (Eksperimen 3) ---
  // DIPANGGIL SETELAH readSensors() supaya THI terbaru dipakai
  autoClimateControl();

  // --- Nextion: kirim perubahan relay/status ke layar ---
  nextionService();

  // --- Firebase ---
  if (wifiConnected && Firebase.ready() && !fbNeedsReconnect) {
    firebaseConnected = true;
    fbBackoff = FB_BACKOFF_MIN;

    if (now - lastFirebaseSend >= FIREBASE_SEND_INTERVAL) {
      lastFirebaseSend = now;
      STAGE(1);
      sendSensorData();
    }
    if (now - lastHistorySave >= HISTORY_INTERVAL) {
      lastHistorySave = now;
      STAGE(2);
      saveHistory();
    }

    // Heartbeat (Eksperimen 6): uptime, RSSI, free heap — 1x/menit
    static unsigned long lastHeartbeat = 0;
    if (now - lastHeartbeat >= HEARTBEAT_INTERVAL) {
      lastHeartbeat = now;
      FirebaseJson hb;
      hb.set("uptime_s", (long)(millis() / 1000));
      hb.set("wifi_rssi", WiFi.RSSI());
      hb.set("free_heap", ESP.getFreeHeap());
      hb.set("epoch", (int)time(nullptr));
      hb.set("min_heap", (int)ESP.getMinFreeHeap());                                   // [v1.2-log P9]
      hb.set("largest", (int)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
      STAGE(3);
      Firebase.RTDB.updateNode(&fbdo, "heartbeat", &hb);
      Firebase.RTDB.push(&fbdo, "heartbeat_log", &hb);
    }
  }
  else if (wifiConnected) {
    firebaseConnected = false;
    if (now - lastFbRetry >= fbBackoff) {
      lastFbRetry = now;
      logMsg("[Firebase] Reconnect (backoff " + String(fbBackoff / 1000) + "s)");
      esp_task_wdt_reset();  // tendang watchdog sebelum operasi blocking
      STAGE(4);
      setupFirebase();
      if (firebaseConnected) fbBackoff = FB_BACKOFF_MIN;
      else fbBackoff = min(fbBackoff * 2UL, FB_BACKOFF_MAX);
    }
  }
  else {
    firebaseConnected = false;
  }

  // --- NTP resync berkala + sinkron DS1307 ---
  static unsigned long lastNtpSync = 0;
  if (wifiConnected && now - lastNtpSync >= NTP_RESYNC_INTERVAL) {
    lastNtpSync = now;
    struct tm timeinfo;
    if (getLocalTime(&timeinfo, 100)) {
      if (rtcOk) {
        rtc.adjust(DateTime(
          timeinfo.tm_year + 1900, timeinfo.tm_mon + 1, timeinfo.tm_mday,
          timeinfo.tm_hour, timeinfo.tm_min, timeinfo.tm_sec));
      }
      rtcFromCompile = false;
    }
    configTime(7 * 3600, 0, "pool.ntp.org", "time.nist.gov");
  }

  // [v1.2-log P9]
  static unsigned long lastHealth = 0;
  if (now - lastHealth >= 10000) { lastHealth = now; logHealth(); }

  updateTime();

  unsigned long loopDt = millis() - loopT0;
  if (loopDt > 2000) Serial.printf("%s[SLOW] loop %lums lastStage=%u\n", tstamp().c_str(), loopDt, (unsigned)lastStage);
  STAGE(0);
  esp_task_wdt_reset();
}
