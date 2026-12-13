// Barış Çiçeği - kamera kartı (AI Thinker ESP32-CAM)
//
// Telefondan canlı önizleme, WiFi dayanıklılığı ve SD karta zamanlı çekim.
// Saat NTP'den (İstanbul); saat yokken çekim yapılmaz. Gündüz/gece Supabase'deki son isik_yuzde'ye
// göre (histerezisli), okunamazsa saate göre seçilir. Çekimler saate hizalıdır (gündüz :00 :10 ..).
// Her kare SD'ye yazılır ve Supabase fotograflar deposuna (YYYY-AA-GG/dosya.jpg) yüklenir; yükleme
// başarılıysa fotograflar tablosuna satır eklenir. Yükleme hatası SD kaydını ve çekim düzenini bozmaz.
// Gece: flaş PWM, pozlama/kazanç/beyaz dengesi elle; çekimden sonra otomatiğe dönülür.
// SD 1-bit modda (GPIO 2, 14, 15), GPIO4 flaşa kalır. SD yoksa seri ekrana yazılır, yayın sürer.
//
// Sayfalar:
//   /            canlı önizleme (sürekli /capture yeniler)
//   /capture     tam çözünürlük JPEG (taze kare)
//   /test_gece   gece ayarlarıyla (flaş, elle pozlama) hemen bir kare; SD'ye ve Supabase'e kaydedilmez
//   /test_gunduz gündüz ayarlarıyla hemen bir kare; kaydedilmez
//   /ayar?ae=N   otomatik pozlama seviyesi, -2..2
//   /durum       mevcut ayarlar (metin)
//
// Ağ dayanıklılığı (sensör kartıyla aynı):
//   - Modem uykusu kapalı, bağlıyken WIFI_CANLI_TUT_SN'de bir ağ geçidine küçük UDP paketi.
//   - Çekirdeğin otomatik yeniden bağlanması ve WiFiMulti kullanılmaz. wifiBakim() bağlantı yokken
//     WIFI_DENEME_ARALIK_SN'de bir: disconnect, arka planda tarama, kayıtlı ağların en güçlüsüne
//     BSSID/kanal sabitlemeden begin. Hiçbir adım loop'u bekletmez.
//   - WIFI_RESTART_DK bağlantı yoksa ESP.restart; art arda ikinci ve sonrakiler açılıştan
//     WIFI_RESTART_ARA_DK sonra. Sayaç RTC belleğinde.
//   - Donanım watchdog'u (WDT_SN); kare çekimi ve yükleme sırasında adım adım beslenir.

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <WebServer.h>
#include <esp_system.h>
#include <esp_task_wdt.h>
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

WiFiUDP udp;
WebServer sunucu(80);
int aeSeviye = GUNDUZ_AE_SEVIYE;
bool sdVar = false;
bool saatYazildi = false;
long sonSlot = -1;               // son kontrol edilen GUNDUZ_CEKIM_DK dilimi (epoch / aralık)
long sonGeceSlot = -1;           // son gece çekiminin GECE_CEKIM_DK dilimi
bool geceModu = false;           // histerezis için önceki mod
bool modBelirlendi = false;
unsigned long sonCanliTut = 0;
unsigned long sonDurum = 0;

// Kayıtlı ağlar (secrets.h); adı boş olan atlanır
struct KayitliAg { const char *ad; const char *sifre; };
const KayitliAg AGLAR[] = {{WIFI1_AD, WIFI1_SIFRE}, {WIFI2_AD, WIFI2_SIFRE}};
const int AG_SAYISI = sizeof(AGLAR) / sizeof(AGLAR[0]);

// Bloklamayan yeniden bağlanma durumu (wifiBakim)
enum WifiAsama : uint8_t { WIFI_BEKLE, WIFI_KESILIYOR, WIFI_TARAMA, WIFI_BAGLANIYOR };
WifiAsama wifiAsama = WIFI_BEKLE;
bool wifiBagliydi = false;
unsigned long sonWifiBagli = 0;          // son bağlı görüldüğü an (ya da açılış)
unsigned long sonWifiDeneme = 0;
unsigned long wifiAsamaBaslangic = 0;
unsigned long sonWifiYokRaporu = 0;
uint32_t wifiDenemeNo = 0;
const char *denenenAg = "";
int denenenIndeks = 0;
bool girisTekrarYapildi = false;
unsigned long girisTekrarZamani = 0;
volatile uint8_t sonKopmaSebebi = 0;     // olay görevinden yazılır
volatile bool olayBagli = false;

// RTC belleği: ESP.restart ve watchdog'dan sağ çıkar; fiş çekilince (POWERON) sıfırlanır.
const uint32_t RTC_IMZA = 0xCA4E0001u;
RTC_NOINIT_ATTR uint32_t rtcImza;
RTC_NOINIT_ATTR uint32_t wifiRestartSayisi;   // bağlanamadığı için art arda kaç kez yeniden başladı

static const char SAYFA[] PROGMEM = R"HTML(<!doctype html><html><head>
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>kamera_kart</title>
<style>body{font-family:sans-serif;margin:8px;background:#111;color:#eee}
img{width:100%;height:auto;border:1px solid #444}button{font-size:18px;margin:4px;padding:8px 12px}</style>
</head><body>
<div><button onclick="canli=!canli;if(canli)yenile()">Canli ac/kapa</button>
AE: <button onclick="ae(-2)">-2</button><button onclick="ae(-1)">-1</button><button onclick="ae(0)">0</button><button onclick="ae(1)">+1</button><button onclick="ae(2)">+2</button>
<button onclick="test('gece')">Test gece</button><button onclick="test('gunduz')">Test gunduz</button>
<span id="d"></span></div>
<img id="g">
<script>
var canli=true;
function yenile(){var i=document.getElementById('g');i.onload=i.onerror=function(){if(canli)setTimeout(yenile,300)};i.src='/capture?t='+Date.now();}
function test(m){canli=false;var i=document.getElementById('g');i.onload=i.onerror=null;i.src='/test_'+m+'?t='+Date.now();}
function ae(n){fetch('/ayar?ae='+n).then(r=>r.text()).then(t=>document.getElementById('d').textContent=t);}
fetch('/durum').then(r=>r.text()).then(t=>document.getElementById('d').textContent=t);
yenile();
</script></body></html>)HTML";

// ================= Kamera =================
void otomatikAyarlar();
bool wifiBagli();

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
  // fb_count 1: atılan kareden sonra alınan kare, flaş ve elle pozlama ayarlandıktan sonra pozlanmış olur
  // (2 tamponla eski ayarlarla çekilmiş bir kare kuyrukta bekleyebiliyordu).
  if (psramFound()) {
    c.frame_size = FRAMESIZE_UXGA;   // 1600x1200
    c.jpeg_quality = 10;
    c.fb_count = 1;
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
  otomatikAyarlar();   // gündüz modu gibi
  Serial.printf("Kamera tamam. PSRAM: %s, sensor PID: 0x%x\n", psramFound() ? "var" : "yok", s->id.PID);
  return true;
}

// Kareyi tarayıcıya gönderir (parça parça, watchdog beslenerek) ve bırakır.
void jpegGonder(camera_fb_t *fb) {
  sunucu.sendHeader("Cache-Control", "no-store");
  sunucu.setContentLength(fb->len);
  sunucu.send(200, "image/jpeg", "");
  WiFiClient istemci = sunucu.client();
  for (size_t i = 0; i < fb->len && istemci.connected(); i += 4096) {
    esp_task_wdt_reset();
    istemci.write(fb->buf + i, min((size_t)4096, fb->len - i));
  }
  esp_camera_fb_return(fb);
}

void kareGonder() {
  esp_task_wdt_reset();
  // Bekleyen eski kareyi at, taze kare al
  camera_fb_t *fb = esp_camera_fb_get();
  if (fb) esp_camera_fb_return(fb);
  fb = esp_camera_fb_get();
  if (!fb) {
    sunucu.send(500, "text/plain", "kare alinamadi");
    return;
  }
  jpegGonder(fb);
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

// Otomatik pozlama, kazanç ve beyaz dengesi (gündüz ve önizleme).
void otomatikAyarlar() {
  sensor_t *s = esp_camera_sensor_get();
  s->set_wb_mode(s, 0);
  s->set_whitebal(s, 1);
  s->set_awb_gain(s, 1);
  s->set_exposure_ctrl(s, 1);
  s->set_aec2(s, 1);
  s->set_gain_ctrl(s, 1);
  s->set_ae_level(s, aeSeviye);
}

// O moddaki ayarlarla bir kare çeker; dönen kareyi çağıran esp_camera_fb_return ile bırakır.
// Gece: elle pozlama/kazanç ve sabit beyaz dengesi, flaş FLAS_ON_SURE_MS önce yanar, GECE_ATILAN_KARE
// kare atılır, asıl kare çekilir, flaş söner (en fazla FLAS_MAKS_SURE_MS yanık), otomatiğe dönülür.
camera_fb_t *kareCek(bool gece) {
  esp_task_wdt_reset();
  if (!gece) {
    camera_fb_t *at = esp_camera_fb_get();   // ayarlar otursun diye bir kare atılır
    if (at) esp_camera_fb_return(at);
    esp_task_wdt_reset();
    return esp_camera_fb_get();
  }

  sensor_t *s = esp_camera_sensor_get();
  s->set_exposure_ctrl(s, 0);
  s->set_aec2(s, 0);
  s->set_aec_value(s, GECE_POZLAMA);
  s->set_gain_ctrl(s, 0);
  s->set_agc_gain(s, GECE_KAZANC);
  s->set_whitebal(s, 1);
  s->set_awb_gain(s, 1);
  s->set_wb_mode(s, GECE_WB_MODU);

  unsigned long flasBas = millis();
  flasYak(FLAS_GUCU_YUZDE);
  delay(FLAS_ON_SURE_MS);
  int atilan = 0;
  // Atma, flaş süresinin yarısını aşmasın; asıl kareye zaman kalsın.
  while (atilan < GECE_ATILAN_KARE && millis() - flasBas < FLAS_MAKS_SURE_MS / 2) {
    esp_task_wdt_reset();
    camera_fb_t *at = esp_camera_fb_get();
    if (at) esp_camera_fb_return(at);
    atilan++;
  }
  esp_task_wdt_reset();
  camera_fb_t *fb = esp_camera_fb_get();
  flasYak(0);
  unsigned long flasSure = millis() - flasBas;
  otomatikAyarlar();
  esp_task_wdt_reset();
  Serial.printf("Gece: flas %%%d %lu ms yandi%s, %d kare atildi, pozlama=%d kazanc=%d wb=%d\n", FLAS_GUCU_YUZDE,
                flasSure, flasSure > FLAS_MAKS_SURE_MS ? " (SINIR ASILDI)" : "", atilan, GECE_POZLAMA,
                GECE_KAZANC, GECE_WB_MODU);
  return fb;
}

// ================= Supabase yükleme =================
// "https://xxx.supabase.co" -> "xxx.supabase.co"
String supabaseHost() {
  String u = SUPABASE_URL;
  int p = u.indexOf("://");
  if (p >= 0) u = u.substring(p + 3);
  int s = u.indexOf('/');
  if (s >= 0) u = u.substring(0, s);
  return u;
}

// fotograflar deposuna JPEG yükler: POST /storage/v1/object/fotograflar/<yol>, sadece apikey başlığı.
// Gövde YUKLEME_PARCA_BAYT parçalarla yazılır, her parçada watchdog beslenir.
// HTTP kodunu döndürür; < 0 bağlantı/gönderim hatası.
int depoyaYukle(const String &yol, const uint8_t *veri, size_t boy) {
  esp_task_wdt_reset();
  WiFiClientSecure c;
  c.setInsecure();
  c.setHandshakeTimeout(10);
  String host = supabaseHost();
  if (!c.connect(host.c_str(), 443)) return -1;
  esp_task_wdt_reset();
  c.printf("POST /storage/v1/object/fotograflar/%s HTTP/1.1\r\n", yol.c_str());
  c.printf("Host: %s\r\n", host.c_str());
  c.printf("apikey: %s\r\n", SUPABASE_ANON_ANAHTAR);
  c.print("Content-Type: image/jpeg\r\n");
  c.printf("Content-Length: %u\r\n", (unsigned)boy);
  c.print("Connection: close\r\n\r\n");

  size_t gonderilen = 0;
  unsigned long bas = millis();
  while (gonderilen < boy && millis() - bas < YUKLEME_EN_UZUN_SN * 1000UL) {
    esp_task_wdt_reset();
    size_t w = c.write(veri + gonderilen, min((size_t)YUKLEME_PARCA_BAYT, boy - gonderilen));
    if (w == 0) {
      if (!c.connected()) break;
      delay(10);
      continue;
    }
    gonderilen += w;
  }
  if (gonderilen < boy) {
    Serial.printf("Depo: gonderim yarim kaldi (%u/%u bayt)\n", (unsigned)gonderilen, (unsigned)boy);
    c.stop();
    return -2;
  }

  // Cevabın ilk satırı: "HTTP/1.1 200 OK"
  bas = millis();
  while (!c.available() && c.connected() && millis() - bas < 10000UL) { esp_task_wdt_reset(); delay(10); }
  String ilk = c.readStringUntil('\n');
  int bosluk = ilk.indexOf(' ');
  int kod = bosluk > 0 ? ilk.substring(bosluk + 1).toInt() : -3;
  if (kod != 200) {   // hata gövdesinden kısa bir parça
    String govde;
    bas = millis();
    while (millis() - bas < 2000UL && govde.length() < 400 && (c.connected() || c.available())) {
      while (c.available() && govde.length() < 400) govde += (char)c.read();
      delay(5);
    }
    int g = govde.indexOf("\r\n\r\n");
    Serial.printf("Depo HTTP %d: %s\n", kod, g >= 0 ? govde.substring(g + 4).c_str() : "");
  }
  c.stop();
  esp_task_wdt_reset();
  return kod;
}

// fotograflar tablosuna satır: dosya_yolu, boyut_bayt, aydinlatma, demo. HTTP kodu (201 başarılı).
int fotografSatiri(const String &yol, size_t boy, bool gece) {
  esp_task_wdt_reset();
  WiFiClientSecure istemci;
  istemci.setInsecure();
  istemci.setHandshakeTimeout(10);
  HTTPClient http;
  http.setConnectTimeout(5000);
  http.setTimeout(10000);
  if (!http.begin(istemci, String(SUPABASE_URL) + "/rest/v1/fotograflar")) return -1;
  http.addHeader("Content-Type", "application/json");
  http.addHeader("apikey", SUPABASE_ANON_ANAHTAR);
  http.addHeader("Prefer", "return=minimal");
  String j = "{\"dosya_yolu\":\"" + yol + "\",\"boyut_bayt\":" + String((unsigned)boy) +
             ",\"aydinlatma\":\"" + (gece ? "gece" : "gunduz") + "\",\"demo\":" + (DEMO_MODU ? "true" : "false") + "}";
  int kod = http.POST(j);
  if (kod != 201) Serial.printf("fotograflar HTTP %d: %s\n", kod, http.getString().c_str());
  http.end();
  esp_task_wdt_reset();
  return kod;
}

// Kareyi depoya yükler, başarılıysa tabloya satır ekler. Hata çekim düzenini bozmaz.
void supabaseyeGonder(const struct tm &t, const char *ad, camera_fb_t *fb, bool gece) {
  if (strlen(SUPABASE_URL) == 0 || strlen(SUPABASE_ANON_ANAHTAR) == 0) return;
  if (!wifiBagli()) { Serial.println("Supabase: WiFi yok, yuklenmedi (SD'de var)"); return; }
  char gun[12];
  strftime(gun, sizeof(gun), "%Y-%m-%d", &t);
  String yol = String(gun) + "/" + (ad[0] == '/' ? ad + 1 : ad);
  unsigned long bas = millis();
  int depo = depoyaYukle(yol, fb->buf, fb->len);
  if (depo != 200) {
    Serial.printf("Supabase: %s yuklenemedi (depo %d), SD'de var\n", yol.c_str(), depo);
    return;
  }
  int satir = fotografSatiri(yol, fb->len, gece);
  Serial.printf("Supabase: %s depo %d, satir %d (%lu ms)\n", yol.c_str(), depo, satir, millis() - bas);
}

// /test_gece ve /test_gunduz: o moddaki ayarlarla (gece: flaş, elle pozlama) hemen bir kare çekip
// tarayıcıda gösterir. SD'ye ve Supabase'e kaydetmez. Pozlama ve kadraj ayarı için.
void testKaresi(bool gece) {
  camera_fb_t *fb = kareCek(gece);
  if (!fb) {
    sunucu.send(500, "text/plain", "kare alinamadi");
    return;
  }
  Serial.printf("Test karesi (%s): %u bayt, kaydedilmedi\n", gece ? "gece" : "gunduz", (unsigned)fb->len);
  jpegGonder(fb);
}

// Zamanlı çekim: kareyi çekip SD'ye yazar, sonra Supabase'e yükler.
void fotoCek(const struct tm &t, bool gece) {
  char ad[48];
  strftime(ad, sizeof(ad), "/%Y-%m-%d_%H-%M", &t);
  if (gece) strcat(ad, "_gece");
  strcat(ad, ".jpg");

  camera_fb_t *fb = kareCek(gece);
  if (!fb) { Serial.printf("Foto: kare alinamadi (%s)\n", ad); return; }

  if (!sdVar) sdVar = sdBaslat();   // SD sonradan takılmış olabilir
  if (!sdVar) {
    Serial.printf("Foto: SD yok, %s SD'ye kaydedilmedi\n", ad);
  } else {
    esp_task_wdt_reset();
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
  }
  supabaseyeGonder(t, ad, fb, gece);   // SD kaydından bağımsız
  esp_camera_fb_return(fb);
}

// ================= Gündüz/gece seçimi =================
// 1970-01-01'den bu yana gün (proleptik Gregoryen); timegm yerine.
long gunSayisi(int y, int m, int d) {
  y -= m <= 2;
  long era = (y >= 0 ? y : y - 399) / 400;
  long yoe = y - era * 400;
  long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}

// PostgREST timestamptz: "2026-12-07T15:27:42.123456+00:00" -> epoch (UTC)
bool zamanCoz(const char *z, time_t &sonuc) {
  int y, mo, d, h, mi, s;
  if (sscanf(z, "%d-%d-%dT%d:%d:%d", &y, &mo, &d, &h, &mi, &s) != 6) return false;
  const char *p = z + 19;
  if (*p == '.') { p++; while (*p >= '0' && *p <= '9') p++; }
  long fark = 0;
  if (*p == '+' || *p == '-') {
    int oh = 0, om = 0;
    sscanf(p + 1, "%d:%d", &oh, &om);
    fark = (oh * 3600L + om * 60L) * (*p == '-' ? -1 : 1);
  }
  sonuc = (time_t)(gunSayisi(y, mo, d) * 86400L + h * 3600L + mi * 60L + s - fark);
  return true;
}

// Supabase'den olcumler'in son satırı. true: isik ve satırın yaşı (sn) okundu.
// Sadece apikey başlığı (publishable anahtar). Başarısızlık sebebi seri ekrana yazılır.
bool sonIsikOku(float &isik, long &yasSn) {
  if (!wifiBagli()) { Serial.print("Isik: WiFi yok"); return false; }
  esp_task_wdt_reset();
  WiFiClientSecure istemci;
  istemci.setInsecure();
  istemci.setHandshakeTimeout(10);
  HTTPClient http;
  http.setConnectTimeout(5000);
  http.setTimeout(10000);
  // Demo ölçümleri normal modda gece/gündüz kararına girmez; DEMO_MODU 1 iken sadece demo satırları okunur.
  String url = String(SUPABASE_URL) + "/rest/v1/olcumler?select=zaman,isik_yuzde&demo=eq." +
               (DEMO_MODU ? "true" : "false") + "&order=zaman.desc&limit=1";
  if (!http.begin(istemci, url)) { Serial.print("Isik: istek kurulamadi"); return false; }
  http.addHeader("apikey", SUPABASE_ANON_ANAHTAR);
  int kod = http.GET();
  String g = kod == 200 ? http.getString() : String();
  http.end();
  esp_task_wdt_reset();
  if (kod != 200) { Serial.printf("Isik: HTTP %d", kod); return false; }
  // [{"zaman":"...","isik_yuzde":39}]
  int z = g.indexOf("\"zaman\":\"");
  int i = g.indexOf("\"isik_yuzde\":");
  if (z < 0 || i < 0) { Serial.printf("Isik: cevap anlasilmadi '%s'", g.substring(0, 80).c_str()); return false; }
  String deger = g.substring(i + 13);
  deger.trim();
  if (deger.startsWith("null")) { Serial.print("Isik: son satirda isik_yuzde bos"); return false; }
  isik = deger.toFloat();
  time_t zaman;
  if (!zamanCoz(g.c_str() + z + 9, zaman)) { Serial.print("Isik: zaman anlasilmadi"); return false; }
  yasSn = (long)(time(nullptr) - zaman);
  return true;
}

bool saateGoreGece(const struct tm &t) {
  int dk = t.tm_hour * 60 + t.tm_min;
  return !(dk >= GUNDUZ_BASLA_DK && dk < GUNDUZ_BITIS_DK);
}

// Her GUNDUZ_CEKIM_DK diliminde bir kez çağrılır; okunan isik_yuzde ve kararı seri ekrana yazar.
bool modSec(const struct tm &t) {
  float isik = NAN;
  long yas = 0;
  bool okundu = sonIsikOku(isik, yas);
  if (okundu && yas <= ISIK_EN_ESKI_DK * 60L) {
    bool onceki = modBelirlendi ? geceModu : saateGoreGece(t);
    if (isik < ISIK_GECE_ESIK) geceModu = true;
    else if (isik > ISIK_GECE_ESIK + ISIK_HISTEREZIS) geceModu = false;
    else geceModu = onceki;
    Serial.printf("Mod: isik_yuzde=%.1f (%ld sn once), esik %d/%d -> %s\n", isik, yas, ISIK_GECE_ESIK,
                  ISIK_GECE_ESIK + ISIK_HISTEREZIS, geceModu ? "gece" : "gunduz");
  } else {
    geceModu = saateGoreGece(t);
    if (okundu) Serial.printf("Mod: isik_yuzde=%.1f ama %ld dk eski", isik, yas / 60);
    Serial.printf(" -> saate gore %s\n", geceModu ? "gece" : "gunduz");
  }
  modBelirlendi = true;
  return geceModu;
}

// Her GUNDUZ_CEKIM_DK diliminde (saate hizalı) mod seçilir. Gündüz her dilimde, gece
// GECE_CEKIM_DK diliminde bir kez çekilir.
void zamanliCekim() {
  struct tm t;
  if (!saatHazir(t)) return;
  if (!saatYazildi) {
    saatYazildi = true;
    Serial.printf("Saat alindi: %04d-%02d-%02d %02d:%02d:%02d\n", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday,
                  t.tm_hour, t.tm_min, t.tm_sec);
  }
  time_t simdi = time(nullptr);
  long slot = (long)(simdi / (GUNDUZ_CEKIM_DK * 60L));
  if (slot == sonSlot) return;
  sonSlot = slot;
  bool gece = modSec(t);
  if (gece) {
    long geceSlot = (long)(simdi / (GECE_CEKIM_DK * 60L));
    if (geceSlot == sonGeceSlot) return;   // bu yarım saatte gece karesi çekildi
    sonGeceSlot = geceSlot;
  }
  fotoCek(t, gece);
}

// ================= Ağ =================
String durumMetni() {
  return "AE=" + String(aeSeviye) + " RSSI=" + String(WiFi.RSSI()) + "dBm";
}

bool wifiBagli() { return WiFi.status() == WL_CONNECTED; }

// Kopma sebebinin Türkçe açıklaması (seri ekran için).
const char *sebepAciklama(uint8_t s) {
  switch (s) {
    case 2: case 4:    return "etkin nokta hareketsizlikten atti";
    case 3:            return "etkin nokta kapandi ya da karti atti";
    case 8:            return "kart kendisi birakti";
    case 15: case 204: return "el sikisma zaman asimi (sifre ya da zayif sinyal)";
    case 200:          return "etkin noktanin sinyali kayboldu (kapandi ya da uzak)";
    case 201:          return "etkin nokta gorunmuyor";
    case 202:          return "kimlik dogrulama basarisiz (sifre?)";
    case 203:          return "baglanma reddedildi";
    default:           return "";
  }
}

// Olay görevinde çalışır: sadece kaydeder ve yazar, bağlanma işi wifiBakim()'de.
void wifiOlay(WiFiEvent_t olay, WiFiEventInfo_t bilgi) {
  if (olay == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
    uint8_t s = bilgi.wifi_sta_disconnected.reason;
    sonKopmaSebebi = s;
    if (olayBagli)
      Serial.printf("WiFi koptu, sebep=%d %s: %s\n", s, WiFi.disconnectReasonName((wifi_err_reason_t)s),
                    sebepAciklama(s));
    olayBagli = false;
  } else if (olay == ARDUINO_EVENT_WIFI_STA_GOT_IP) {
    olayBagli = true;
  }
}

void wifiAyarla() {
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);          // modem uykusu kapalı: etkin nokta kartı sessiz sanıp atmasın
  WiFi.setAutoReconnect(false);  // yeniden bağlanmayı wifiBakim() yapar
}

void wifiBaglandi() {
  Serial.printf("WiFi baglandi: '%s' rssi=%d IP=http://%s", WiFi.SSID().c_str(), WiFi.RSSI(),
                WiFi.localIP().toString().c_str());
  if (wifiDenemeNo) Serial.printf(" (deneme #%u, %lu sn)", wifiDenemeNo, (millis() - wifiAsamaBaslangic) / 1000);
  Serial.println();
  Serial.printf("Ag gecidi=%s DNS=%s\n", WiFi.gatewayIP().toString().c_str(), WiFi.dnsIP(0).toString().c_str());
  wifiDenemeNo = 0;
  wifiRestartSayisi = 0;
}

void wifiDenemeBitti(const char *sonuc, bool sebepYaz = false) {
  uint8_t s = sonKopmaSebebi;
  Serial.printf("WiFi deneme #%u '%s': %s", wifiDenemeNo, denenenAg, sonuc);
  if (sebepYaz && s)
    Serial.printf(" (sebep=%d %s %s)", s, WiFi.disconnectReasonName((wifi_err_reason_t)s), sebepAciklama(s));
  Serial.println();
  wifiAsama = WIFI_BEKLE;
}

// Kayıtlı bir ağa begin ve sonucu beklemeye geç. rssi 0: taramasız deneme.
void agaBaglan(int a, int32_t rssi, const char *not_) {
  denenenIndeks = a;
  denenenAg = AGLAR[a].ad;
  if (rssi) Serial.printf("WiFi deneme #%u: '%s' rssi=%d, baglaniyor\n", wifiDenemeNo, denenenAg, rssi);
  else Serial.printf("WiFi deneme #%u: %s -> taramasiz '%s' deneniyor\n", wifiDenemeNo, not_, denenenAg);
  sonKopmaSebebi = 0;
  girisTekrarYapildi = false;
  girisTekrarZamani = 0;
  WiFi.begin(AGLAR[a].ad, AGLAR[a].sifre);  // BSSID ve kanal sabitlenmez
  wifiAsamaBaslangic = millis();
  wifiAsama = WIFI_BAGLANIYOR;
}

// Tarama işe yaramadıysa kayıtlı ağlar sırayla taramasız denenir (sürücü ağı kendisi arar).
// 7 Aralık: kamerada arka plan taraması sürekli düştü, bağlanma hiç denenemedi.
int siradakiAg = 0;
void taramasizBaglan(const char *neden) {
  for (int i = 0; i < AG_SAYISI; i++) {
    int a = (siradakiAg + i) % AG_SAYISI;
    if (strlen(AGLAR[a].ad)) {
      siradakiAg = (a + 1) % AG_SAYISI;
      agaBaglan(a, 0, neden);
      return;
    }
  }
  wifiDenemeBitti("kayitli ag yok (secrets.h)");
}

// Her loop turunda çağrılır, hiçbir adımda beklemez. Sensör kartındaki wifiBakim() ile aynı:
// disconnect -> WIFI_KESME_BEKLEME_MS -> arka planda tarama -> en güçlü kayıtlı ağa begin -> sonuç
// WIFI_BAGLANMA_BEKLEME_SN boyunca her turda kontrol. Tarama düşer ya da kayıtlı ağ görünmezse kayıtlı
// ağlar sırayla taramasız denenir. Etkin nokta girişi reddederse (2, 15, 204) aynı denemede 1 sn sonra bir kez daha.
void wifiBakim() {
  unsigned long simdi = millis();

  if (wifiBagli()) {
    if (!wifiBagliydi) wifiBaglandi();
    wifiBagliydi = true;
    wifiAsama = WIFI_BEKLE;
    sonWifiBagli = simdi;
    return;
  }
  if (wifiBagliydi) {             // yeni koptu: hemen dene
    wifiBagliydi = false;
    sonWifiBagli = simdi;
    sonWifiDeneme = 0;
    sonWifiYokRaporu = simdi;
    Serial.println("WiFi baglantisi yok, yeniden baglanma basliyor.");
  }

  switch (wifiAsama) {
    case WIFI_BEKLE: {
      if (sonWifiDeneme == 0 || simdi - sonWifiDeneme >= WIFI_DENEME_ARALIK_SN * 1000UL) {
        sonWifiDeneme = simdi ? simdi : 1;
        wifiAsamaBaslangic = simdi;
        wifiDenemeNo++;
        denenenAg = "?";
        WiFi.disconnect();                          // yarım kalmış bağlanmayı durdur, yoksa tarama başlamaz
        wifiAsama = WIFI_KESILIYOR;
      }
      break;
    }

    case WIFI_KESILIYOR:
      if (simdi - wifiAsamaBaslangic >= WIFI_KESME_BEKLEME_MS) {
        wifiAsamaBaslangic = simdi;
        if (WiFi.scanNetworks(true) == WIFI_SCAN_FAILED) taramasizBaglan("tarama baslatilamadi");
        else wifiAsama = WIFI_TARAMA;
      }
      break;

    case WIFI_TARAMA: {
      int16_t n = WiFi.scanComplete();
      if (n == WIFI_SCAN_RUNNING) {
        if (simdi - wifiAsamaBaslangic > 10000UL) { WiFi.scanDelete(); taramasizBaglan("tarama zaman asimi"); }
        break;
      }
      if (n < 0) {
        char m[48];
        snprintf(m, sizeof(m), "tarama basarisiz (kod %d, %lu ms)", n, simdi - wifiAsamaBaslangic);
        taramasizBaglan(m);
        break;
      }
      int enIyi = -1;
      int32_t enIyiRssi = INT32_MIN;
      for (int i = 0; i < n; i++) {
        String ad = WiFi.SSID(i);
        for (int a = 0; a < AG_SAYISI; a++)
          if (strlen(AGLAR[a].ad) && ad == AGLAR[a].ad && WiFi.RSSI(i) > enIyiRssi) {
            enIyi = a;
            enIyiRssi = WiFi.RSSI(i);
          }
      }
      WiFi.scanDelete();
      if (enIyi < 0) {
        char m[48];
        snprintf(m, sizeof(m), "kayitli ag gorunmuyor (%d ag tarandi)", n);
        taramasizBaglan(m);   // tarama zayıf ağı kaçırmış olabilir
        break;
      }
      agaBaglan(enIyi, enIyiRssi, "");
      break;
    }

    // Başarısızlık begin'den sonra gelen kopma olayıyla anlaşılır; sebep 8 (kart kendisi bıraktı) sayılmaz.
    case WIFI_BAGLANIYOR: {
      uint8_t s = sonKopmaSebebi;
      if (girisTekrarZamani) {
        if ((long)(simdi - girisTekrarZamani) >= 0) {
          girisTekrarZamani = 0;
          if (WiFi.status() != WL_IDLE_STATUS) {
            sonKopmaSebebi = 0;
            WiFi.begin(AGLAR[denenenIndeks].ad, AGLAR[denenenIndeks].sifre);
          }
        }
      } else if (s && s != WIFI_REASON_ASSOC_LEAVE) {
        if (!girisTekrarYapildi && (s == WIFI_REASON_AUTH_EXPIRE || s == WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT ||
                                    s == WIFI_REASON_HANDSHAKE_TIMEOUT)) {
          girisTekrarYapildi = true;
          girisTekrarZamani = (simdi + 1000UL) ? simdi + 1000UL : 1;
          Serial.printf("WiFi deneme #%u: etkin nokta girisi reddetti (sebep=%d %s), 1 sn sonra ayni agla tekrar\n",
                        wifiDenemeNo, s, WiFi.disconnectReasonName((wifi_err_reason_t)s));
          sonKopmaSebebi = 0;
        } else {
          wifiDenemeBitti("basarisiz", true);
        }
      } else if (simdi - wifiAsamaBaslangic >= WIFI_BAGLANMA_BEKLEME_SN * 1000UL) {
        char m[48];
        snprintf(m, sizeof(m), "%d sn'de baglanamadi (durum=%d)", WIFI_BAGLANMA_BEKLEME_SN, (int)WiFi.status());
        wifiDenemeBitti(m);
      }
      break;
    }
  }

  // Bağlantısız geçen süre: dakikada bir rapor, WIFI_RESTART_DK dolunca yeniden başla.
  unsigned long yok = simdi - sonWifiBagli;
  bool restartIzinli = wifiRestartSayisi == 0 || simdi >= WIFI_RESTART_ARA_DK * 60000UL;
  if (yok >= WIFI_RESTART_DK * 60000UL && restartIzinli) {
    Serial.printf("WiFi %lu dk yok -> kart yeniden basliyor (art arda %u. WiFi restarti)\n", yok / 60000,
                  wifiRestartSayisi + 1);
    wifiRestartSayisi++;
    delay(200);
    ESP.restart();
  }
  if (simdi - sonWifiYokRaporu >= 60000UL) {
    sonWifiYokRaporu = simdi;
    Serial.printf("WiFi %lu dk %lu sn'dir yok", yok / 60000, (yok / 1000) % 60);
    if (yok < WIFI_RESTART_DK * 60000UL)
      Serial.printf(", %lu sn sonra restart", (WIFI_RESTART_DK * 60000UL - yok) / 1000);
    else
      Serial.printf(", restart %lu dk sonra (art arda restartlar arasi en az %d dk)",
                    (WIFI_RESTART_ARA_DK * 60000UL - simdi) / 60000 + 1, WIFI_RESTART_ARA_DK);
    Serial.println();
  }
}

// Bağlıysa ağ geçidine 2 baytlık UDP paketi (9: discard portu, cevap beklenmez).
void canliTut() {
  if (!wifiBagli()) return;
  udp.beginPacket(WiFi.gatewayIP(), 9);
  udp.write((const uint8_t *)"bc", 2);
  udp.endPacket();
}

void durumSatiri() {
  if (wifiBagli())
    Serial.printf("WiFi: bagli '%s' rssi=%d IP=http://%s", WiFi.SSID().c_str(), WiFi.RSSI(),
                  WiFi.localIP().toString().c_str());
  else
    Serial.print("WiFi: yok");
  Serial.printf(" | bellek: %u KB | acik: %lu dk\n", ESP.getFreeHeap() / 1024, millis() / 60000UL);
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

  // Donanım watchdog'u: loop WDT_SN boyunca beslenmezse kart yeniden başlar.
  esp_task_wdt_init(WDT_SN, true);
  esp_task_wdt_add(NULL);

  // RTC belleği: fiş çekildiyse ya da imza tutmuyorsa restart sayacını sıfırla.
  if (sebep == ESP_RST_POWERON || rtcImza != RTC_IMZA) {
    rtcImza = RTC_IMZA;
    wifiRestartSayisi = 0;
  } else if (wifiRestartSayisi) {
    Serial.printf("RTC: art arda WiFi restarti=%u\n", wifiRestartSayisi);
  }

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
  // Bağlanma loop'ta wifiBakim() ile, bloklamadan.

  sunucu.on("/", []() { sunucu.send_P(200, "text/html", SAYFA); });
  sunucu.on("/capture", kareGonder);
  sunucu.on("/test_gece", []() { testKaresi(true); });
  sunucu.on("/test_gunduz", []() { testKaresi(false); });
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
  esp_task_wdt_reset();
  sunucu.handleClient();
  zamanliCekim();
  wifiBakim();
  if (millis() - sonCanliTut >= WIFI_CANLI_TUT_SN * 1000UL) {
    sonCanliTut = millis();
    canliTut();
  }
  if (millis() - sonDurum >= DURUM_SATIRI_SN * 1000UL) {
    sonDurum = millis();
    durumSatiri();
  }
}
