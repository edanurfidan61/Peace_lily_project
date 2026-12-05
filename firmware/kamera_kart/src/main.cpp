// Barış Çiçeği - kamera kartı (AI Thinker ESP32-CAM)
//
// Telefondan canlı önizleme, WiFi dayanıklılığı ve SD karta zamanlı çekim.
// Saat NTP'den (İstanbul); saat yokken çekim yapılmaz. Gündüz/gece saate göre seçilir
// (Supabase isik_yuzde ile seçim ve yükleme E2'de). Çekimler saate hizalıdır (gündüz :00 :10 ..).
// Gece: flaş PWM, pozlama/kazanç/beyaz dengesi elle; çekimden sonra otomatiğe dönülür.
// SD 1-bit modda (GPIO 2, 14, 15), GPIO4 flaşa kalır. SD yoksa seri ekrana yazılır, yayın sürer.
//
// Sayfalar:
//   /            canlı önizleme (sürekli /capture yeniler)
//   /capture     tam çözünürlük JPEG (taze kare)
//   /ayar?ae=N   otomatik pozlama seviyesi, -2..2
//   /durum       mevcut ayarlar (metin)
//
// Ağ dayanıklılığı: modem uykusu kapalı, otomatik yeniden bağlanma açık. WIFI_CANLI_TUT_SN'de bir
// ağ geçidine küçük UDP paketi; bağlı değilse yeniden bağlanma denemesi. Art arda WIFI_KOPUK_LIMIT
// kontrolde bağlantı yoksa WiFi sıfırlanır, o da olmazsa kart yeniden başlar
// (açılıştan YENIDEN_BASLAMA_MIN_DK sonra). Kopma sebebi seri ekrana yazılır.

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiMulti.h>
#include <WiFiUdp.h>
#include <WebServer.h>
#include <esp_system.h>
#include <time.h>
#include "FS.h"
#include "SD_MMC.h"
#include "esp_camera.h"

#include "config.h"
#include "secrets.h"

// AI Thinker ESP32-CAM kamera hattı (kartın üzerinde sabit, değiştirilemez)
#define PWDN_GPIO_NUM   32
#define RESET_GPIO_NUM  -1
#define XCLK_GPIO_NUM    0
#define SIOD_GPIO_NUM   26
#define SIOC_GPIO_NUM   27
#define Y9_GPIO_NUM     35
#define Y8_GPIO_NUM     34
#define Y7_GPIO_NUM     39
#define Y6_GPIO_NUM     36
#define Y5_GPIO_NUM     21
#define Y4_GPIO_NUM     19
#define Y3_GPIO_NUM     18
#define Y2_GPIO_NUM      5
#define VSYNC_GPIO_NUM  25
#define HREF_GPIO_NUM   23
#define PCLK_GPIO_NUM   22

#define DURUM_SATIRI_SN 30   // seri ekrana WiFi durum satırı aralığı
#define FLAS_KANAL       4   // LEDC kanal 4 (zamanlayıcı 2); kamera saati kanal 0 / zamanlayıcı 0'da

WiFiMulti wifiMulti;
WiFiUDP udp;
WebServer sunucu(80);
int aeSeviye = GUNDUZ_AE_SEVIYE;
bool sdVar = false;
bool saatYazildi = false;
long sonSlot = -1;               // son çekimin zaman dilimi (epoch / aralık)
int kopukSayac = 0;              // art arda bağlantısız geçen canlı tutma kontrolü
unsigned long sonCanliTut = 0;
unsigned long sonDurum = 0;

static const char SAYFA[] PROGMEM = R"HTML(<!doctype html><html><head>
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>kamera_kart</title>
<style>body{font-family:sans-serif;margin:8px;background:#111;color:#eee}
img{width:100%;height:auto;border:1px solid #444}button{font-size:18px;margin:4px;padding:8px 12px}</style>
</head><body>
<div><button onclick="canli=!canli;if(canli)yenile()">Canli ac/kapa</button>
AE: <button onclick="ae(-2)">-2</button><button onclick="ae(-1)">-1</button><button onclick="ae(0)">0</button><button onclick="ae(1)">+1</button><button onclick="ae(2)">+2</button>
<span id="d"></span></div>
<img id="g">
<script>
var canli=true;
function yenile(){var i=document.getElementById('g');i.onload=i.onerror=function(){if(canli)setTimeout(yenile,300)};i.src='/capture?t='+Date.now();}
function ae(n){fetch('/ayar?ae='+n).then(r=>r.text()).then(t=>document.getElementById('d').textContent=t);}
fetch('/durum').then(r=>r.text()).then(t=>document.getElementById('d').textContent=t);
yenile();
</script></body></html>)HTML";

// ================= Kamera =================
bool kameraBaslat() {
  camera_config_t c = {};
  c.ledc_channel = LEDC_CHANNEL_0;
  c.ledc_timer = LEDC_TIMER_0;
  c.pin_d0 = Y2_GPIO_NUM; c.pin_d1 = Y3_GPIO_NUM; c.pin_d2 = Y4_GPIO_NUM; c.pin_d3 = Y5_GPIO_NUM;
  c.pin_d4 = Y6_GPIO_NUM; c.pin_d5 = Y7_GPIO_NUM; c.pin_d6 = Y8_GPIO_NUM; c.pin_d7 = Y9_GPIO_NUM;
  c.pin_xclk = XCLK_GPIO_NUM; c.pin_pclk = PCLK_GPIO_NUM; c.pin_vsync = VSYNC_GPIO_NUM;
  c.pin_href = HREF_GPIO_NUM; c.pin_sccb_sda = SIOD_GPIO_NUM; c.pin_sccb_scl = SIOC_GPIO_NUM;
  c.pin_pwdn = PWDN_GPIO_NUM; c.pin_reset = RESET_GPIO_NUM;
  c.xclk_freq_hz = 20000000;
  c.pixel_format = PIXFORMAT_JPEG;
  c.grab_mode = CAMERA_GRAB_LATEST;
  if (psramFound()) {
    c.frame_size = FRAMESIZE_UXGA;   // 1600x1200
    c.jpeg_quality = 10;
    c.fb_count = 2;
    c.fb_location = CAMERA_FB_IN_PSRAM;
  } else {
    c.frame_size = FRAMESIZE_SVGA;
    c.jpeg_quality = 12;
    c.fb_count = 1;
    c.fb_location = CAMERA_FB_IN_DRAM;
  }
  esp_err_t e = esp_camera_init(&c);
  if (e != ESP_OK) {
    Serial.printf("Kamera baslatilamadi: 0x%x\n", e);
    return false;
  }
  sensor_t *s = esp_camera_sensor_get();
  // Otomatik pozlama, kazanç ve beyaz dengesi açık (gündüz modu gibi)
  s->set_exposure_ctrl(s, 1);
  s->set_aec2(s, 1);
  s->set_gain_ctrl(s, 1);
  s->set_whitebal(s, 1);
  s->set_awb_gain(s, 1);
  s->set_ae_level(s, aeSeviye);
  Serial.printf("Kamera tamam. PSRAM: %s, sensor PID: 0x%x\n", psramFound() ? "var" : "yok", s->id.PID);
  return true;
}

void kareGonder() {
  // Bekleyen eski kareyi at, taze kare al
  camera_fb_t *fb = esp_camera_fb_get();
  if (fb) esp_camera_fb_return(fb);
  fb = esp_camera_fb_get();
  if (!fb) {
    sunucu.send(500, "text/plain", "kare alinamadi");
    return;
  }
  sunucu.sendHeader("Cache-Control", "no-store");
  sunucu.setContentLength(fb->len);
  sunucu.send(200, "image/jpeg", "");
  sunucu.client().write(fb->buf, fb->len);
  esp_camera_fb_return(fb);
}

// ================= SD ve zamanlı çekim =================
bool sdBaslat() {
  if (!SD_MMC.begin("/sdcard", true)) {   // true: 1-bit mod
    Serial.println("SD yok ya da baslatilamadi, kayit atlanacak (yayin surer)");
    return false;
  }
  if (SD_MMC.cardType() == CARD_NONE) {
    Serial.println("SD takili degil, kayit atlanacak (yayin surer)");
    SD_MMC.end();
    return false;
  }
  Serial.printf("SD tamam: %llu MB, bos %llu MB\n", SD_MMC.cardSize() / (1024 * 1024),
                (SD_MMC.totalBytes() - SD_MMC.usedBytes()) / (1024 * 1024));
  return true;
}

void flasYak(int yuzde) { ledcWrite(FLAS_KANAL, (255 * yuzde) / 100); }

bool saatHazir(struct tm &t) {
  time_t simdi = time(nullptr);
  localtime_r(&simdi, &t);
  return t.tm_year + 1900 >= 2026;
}

// Kareyi çekip SD'ye yazar. Gece: flaş + elle pozlama/kazanç/beyaz dengesi, sonra otomatiğe dönüş.
void fotoCek(const struct tm &t, bool gece) {
  char ad[48];
  strftime(ad, sizeof(ad), "/%Y-%m-%d_%H-%M", &t);
  if (gece) strcat(ad, "_gece");
  strcat(ad, ".jpg");

  sensor_t *s = esp_camera_sensor_get();
  if (gece) {
    s->set_exposure_ctrl(s, 0);
    s->set_aec_value(s, GECE_POZLAMA);
    s->set_gain_ctrl(s, 0);
    s->set_agc_gain(s, GECE_KAZANC);
    s->set_whitebal(s, 1);
    s->set_wb_mode(s, GECE_WB_MODU);
    flasYak(FLAS_GUCU_YUZDE);
    delay(FLAS_ON_SURE_MS);
  }
  // Ayarlar otursun diye eski kareler atılır (gece 2, gündüz 1)
  for (int i = 0; i < (gece ? 2 : 1); i++) {
    camera_fb_t *at = esp_camera_fb_get();
    if (at) esp_camera_fb_return(at);
  }
  camera_fb_t *fb = esp_camera_fb_get();
  if (gece) {
    flasYak(0);
    s->set_wb_mode(s, 0);
    s->set_exposure_ctrl(s, 1);
    s->set_gain_ctrl(s, 1);
    s->set_ae_level(s, aeSeviye);
  }
  if (!fb) { Serial.printf("Foto: kare alinamadi (%s)\n", ad); return; }

  if (!sdVar) sdVar = sdBaslat();   // SD sonradan takılmış olabilir
  if (!sdVar) {
    Serial.printf("Foto: SD yok, %s kaydedilmedi\n", ad);
    esp_camera_fb_return(fb);
    return;
  }
  File f = SD_MMC.open(ad, FILE_WRITE);
  size_t yazilan = f ? f.write(fb->buf, fb->len) : 0;
  if (f) f.close();
  if (yazilan == fb->len) {
    Serial.printf("Foto: %s %u bayt (%s)\n", ad, (unsigned)fb->len, gece ? "gece" : "gunduz");
  } else {
    Serial.printf("Foto: SD'ye yazilamadi, %s (%u/%u bayt)\n", ad, (unsigned)yazilan, (unsigned)fb->len);
    SD_MMC.end();
    sdVar = false;   // bir sonraki çekimde yeniden denenir
  }
  esp_camera_fb_return(fb);
}

void zamanliCekim() {
  struct tm t;
  if (!saatHazir(t)) return;
  if (!saatYazildi) {
    saatYazildi = true;
    Serial.printf("Saat alindi: %04d-%02d-%02d %02d:%02d:%02d\n", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday,
                  t.tm_hour, t.tm_min, t.tm_sec);
  }
  bool gece = !(t.tm_hour >= GUNDUZ_BASLA_SAAT && t.tm_hour < GUNDUZ_BITIS_SAAT);
  long aralikSn = (gece ? GECE_CEKIM_DK : GUNDUZ_CEKIM_DK) * 60L;
  long slot = (long)(time(nullptr) / aralikSn);
  if (slot == sonSlot) return;
  sonSlot = slot;
  fotoCek(t, gece);
}

// ================= Ağ =================
String durumMetni() {
  return "AE=" + String(aeSeviye) + " RSSI=" + String(WiFi.RSSI()) + "dBm";
}

// ESP32 WiFi kopma sebep kodlarının kısa açıklaması
const char *kopmaAciklama(uint8_t s) {
  switch (s) {
    case 2: case 4:      return "etkin nokta hareketsizlikten atti";
    case 8:              return "kart kendisi birakti";
    case 15: case 204:   return "sifre/el sikisma hatasi";
    case 200:            return "etkin nokta sinyali kayboldu (beacon)";
    case 201:            return "etkin nokta bulunamadi (T420 kapali/uykuda?)";
    case 202: case 203:  return "kimlik dogrulama/iliskilendirme reddedildi";
    default:             return "diger";
  }
}

void wifiOlay(WiFiEvent_t olay, WiFiEventInfo_t bilgi) {
  if (olay == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
    uint8_t s = bilgi.wifi_sta_disconnected.reason;
    Serial.printf("WiFi koptu, sebep=%d (%s)\n", s, kopmaAciklama(s));
  } else if (olay == ARDUINO_EVENT_WIFI_STA_GOT_IP) {
    Serial.printf("WiFi IP aldi: '%s'  http://%s\n", WiFi.SSID().c_str(), WiFi.localIP().toString().c_str());
  }
}

void wifiAyarla() {
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);         // modem uykusu kapalı: etkin nokta kartı sessiz sanıp atmasın
  WiFi.setAutoReconnect(true);
}

// Bağlıysa ağ geçidine 2 baytlık UDP paketi (9: discard portu, cevap beklenmez); kopuksa yeniden dene.
void canliTut() {
  if (WiFi.status() == WL_CONNECTED) {
    udp.beginPacket(WiFi.gatewayIP(), 9);
    udp.write((const uint8_t *)"bc", 2);
    udp.endPacket();
    if (kopukSayac) Serial.println("Baglanti duzeldi.");
    kopukSayac = 0;
    return;
  }
  kopukSayac++;
  Serial.printf("WiFi yok (%d/%d), yeniden deneniyor\n", kopukSayac, WIFI_KOPUK_LIMIT);
  if (kopukSayac < WIFI_KOPUK_LIMIT) {
    wifiMulti.run(5000);
    return;
  }

  Serial.println("Uzun suredir baglanti yok -> WiFi yeniden baslatiliyor");
  WiFi.disconnect(true);
  delay(1000);
  wifiAyarla();
  if (wifiMulti.run(15000) == WL_CONNECTED) {
    Serial.println("WiFi yeniden baslatma ise yaradi.");
    kopukSayac = 0;
    return;
  }
  if (millis() >= YENIDEN_BASLAMA_MIN_DK * 60000UL) {
    Serial.println("Olmadi -> kart yeniden basliyor (ESP.restart)");
    delay(200);
    ESP.restart();
  }
  Serial.printf("Kart %d dk dolmadan acildi, ESP.restart ertelendi.\n", YENIDEN_BASLAMA_MIN_DK);
}

void durumSatiri() {
  if (WiFi.status() == WL_CONNECTED)
    Serial.printf("WiFi: bagli '%s' rssi=%d IP=http://%s", WiFi.SSID().c_str(), WiFi.RSSI(),
                  WiFi.localIP().toString().c_str());
  else
    Serial.print("WiFi: yok");
  Serial.printf(" | kopuk: %d | bellek: %u KB | acik: %lu dk\n", kopukSayac, ESP.getFreeHeap() / 1024,
                millis() / 60000UL);
}

// ================= Ana akış =================
const char *acilisSebebi(esp_reset_reason_t r) {
  switch (r) {
    case ESP_RST_POWERON:  return "guc/EN dugmesi";
    case ESP_RST_SW:       return "yazilim (ESP.restart)";
    case ESP_RST_PANIC:    return "cokme (panic)";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:      return "watchdog";
    case ESP_RST_BROWNOUT: return "brownout (besleme dustu)";
    default:               return "diger";
  }
}

void setup() {
  pinMode(FLAS_PIN, OUTPUT);
  digitalWrite(FLAS_PIN, LOW);  // flaş kapalı
  Serial.begin(115200);
  delay(500);
  esp_reset_reason_t sebep = esp_reset_reason();
  Serial.println("\nBaris Cicegi kamera karti basliyor");
  Serial.printf("Acilis sebebi: %s (%d)\n", acilisSebebi(sebep), (int)sebep);

  if (!kameraBaslat()) {
    Serial.println("Kamera yok, 5 sn sonra yeniden baslatiliyor");
    delay(5000);
    ESP.restart();
  }

  sdVar = sdBaslat();
  // SD başlatıldıktan sonra GPIO4'ü flaş PWM'ine bağla (1-bit modda SD kullanmaz)
  ledcSetup(FLAS_KANAL, 5000, 8);
  ledcAttachPin(FLAS_PIN, FLAS_KANAL);
  flasYak(0);

  WiFi.onEvent(wifiOlay);
  wifiAyarla();
  configTzTime(SAAT_DILIMI, NTP_SUNUCU1, NTP_SUNUCU2);
  if (strlen(WIFI1_AD) > 0) wifiMulti.addAP(WIFI1_AD, WIFI1_SIFRE);
  if (strlen(WIFI2_AD) > 0) wifiMulti.addAP(WIFI2_AD, WIFI2_SIFRE);
  Serial.println("WiFi baglaniyor...");
  if (wifiMulti.run(15000) != WL_CONNECTED)
    Serial.println("WiFi ilk denemede baglanamadi, arka planda denenecek");

  sunucu.on("/", []() { sunucu.send_P(200, "text/html", SAYFA); });
  sunucu.on("/capture", kareGonder);
  sunucu.on("/durum", []() { sunucu.send(200, "text/plain", durumMetni()); });
  sunucu.on("/ayar", []() {
    if (sunucu.hasArg("ae")) {
      aeSeviye = constrain(sunucu.arg("ae").toInt(), -2, 2);
      sensor_t *s = esp_camera_sensor_get();
      s->set_ae_level(s, aeSeviye);
      Serial.printf("AE seviyesi: %d\n", aeSeviye);
    }
    sunucu.send(200, "text/plain", durumMetni());
  });
  sunucu.begin();
  durumSatiri();
}

void loop() {
  sunucu.handleClient();
  zamanliCekim();
  if (millis() - sonCanliTut >= WIFI_CANLI_TUT_SN * 1000UL) {
    sonCanliTut = millis();
    canliTut();
  }
  if (millis() - sonDurum >= DURUM_SATIRI_SN * 1000UL) {
    sonDurum = millis();
    durumSatiri();
  }
}
