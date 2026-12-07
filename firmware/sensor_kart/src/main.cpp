// Barış Çiçeği su stresi izleme - sensör kartı (ESP32 DevKit V1)
// Ölçer: toprak nemi (HW-080/HW-103), hava sıcaklığı ve nemi (DHT22), ışık (LDR modülü).
// MLX90614 (yaprak sıcaklığı) arızalı çıktığı için 1 Aralık'ta çıkarıldı.
// Gösterir (buluttan bağımsız): 16x2 I2C LCD, RGB LED, buzzer.
// Gönderir: ThingSpeak, Supabase, Blynk (config.h'den açılıp kapatılır).
// Yerel sayfa (YEREL_SAYFA): aynı ağda http://<kart IP>/ son ölçümü gösterir, /veri JSON verir.
//
// İki zamanlayıcı var:
//   yerel  (YEREL_ARALIK_SN): ölç, durumu belirle, LCD/LED/buzzer, sulama algıla. İnternet gerekmez.
//   bulut  (BULUT_ARALIGI_SN): eğim tamponuna ekle, buluta gönder (WiFi varsa).
// Ağ dayanıklılığı: modem uykusu kapalı, WIFI_CANLI_TUT_SN'de bir ağ geçidine küçük UDP paketi
// (kopuksa yeniden bağlanma denemesi). ThingSpeak'e art arda GONDERIM_HATA_LIMITI kez ulaşılamazsa
// WiFi yeniden başlatılır, o da olmazsa kart yeniden başlar (açılıştan YENIDEN_BASLAMA_MIN_DK sonra).

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiMulti.h>
#include <WiFiUdp.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <Wire.h>
#include <DHT.h>
#include <LiquidCrystal_I2C.h>
#include <math.h>
#include <time.h>
#include <esp_system.h>

#include "config.h"
#if __has_include("secrets.h")
#include "secrets.h"
#else
#warning "secrets.h bulunamadi, secrets.example.h kullaniliyor. Ag gonderimi calismaz."
#include "secrets.example.h"
#endif

// ---------- Durumlar ----------
// SULAMA (sarkmış ama ıslak) kararı kamera sınıflandırmasını gerektirdiği için
// sunucu/ML tarafında verilir; bu kart 0-2 arasını üretir.
enum Durum : uint8_t { NORMAL = 0, YAKINDA_SULA = 1, SULA = 2 };
const char *DURUM_ADI[] = {"NORMAL", "YAKINDA_SULA", "SULA"};
const char *DURUM_LCD[] = {"IYI   ", "YAKINDA", "SULA! "};

struct Olcum {
  int toprakHam = -1;
  float toprakYuzde = NAN;
  float havaSicaklik = NAN;
  float havaNem = NAN;
  int isikHam = -1;
  float isikYuzde = NAN;
  float vpdKpa = NAN;     // havanın kurutma gücü, hava sıcaklığı ve neminden
  float nemEgimi = NAN;   // %/saat, son 6 saat
  float sulaEsigineSaat = NAN;
  Durum durum = NORMAL;
  int rssi = 0;
};

DHT dht(PIN_DHT, DHT22);
LiquidCrystal_I2C lcd(LCD_ADRES, 16, 2);
bool lcdVar = false;
WiFiMulti wifiMulti;
WiFiUDP udp;
int ardisikHata = 0;             // art arda başarısız gönderim (sadece WiFi yok ya da HTTP kodu < 0)
unsigned long sonCanliTut = 0;
WebServer sunucu(80);
bool mdnsBasladi = false;

Olcum son;                       // en son yerel ölçüm
char sonOlcumZamani[20] = "-";   // son yerel ölçümün saati (yerel sayfa için)
int sonThingspeakKod = 0, sonSupabaseKod = 0;
float nemTampon[EGIM_PENCERE_OLCUM];
int tamponSayi = 0, tamponIndeks = 0;
float sonEgim = NAN;
float oncekiYerelNem = NAN;
Durum oncekiDurum = NORMAL;
unsigned long sonYerel = 0, sonBulut = 0, sonWifiDeneme = 0, sonHatirlatma = 0;
unsigned long sulamaMesajiBitis = 0;   // "Tesekkurler" mesajı ve mavi LED ne zamana kadar
bool ilkTur = true;

// ================= Sensör okuma =================
int toprakHamOku() {
  digitalWrite(PIN_TOPRAK_VCC, HIGH);
  delay(TOPRAK_ISINMA_MS);
  long toplam = 0;
  for (int i = 0; i < TOPRAK_ORNEK_SAYISI; i++) {
    toplam += analogRead(PIN_TOPRAK_AO);
    delay(10);
  }
  digitalWrite(PIN_TOPRAK_VCC, LOW);  // paslanmayı azaltmak için hemen kapat
  return toplam / TOPRAK_ORNEK_SAYISI;
}

float hamdanYuzde(int ham) {
  float y = 100.0f * (TOPRAK_HAM_KURU - ham) / float(TOPRAK_HAM_KURU - TOPRAK_HAM_ISLAK);
  return constrain(y, 0.0f, 100.0f);
}

int isikHamOku() {
  long toplam = 0;
  for (int i = 0; i < 10; i++) {
    toplam += analogRead(PIN_LDR);
    delay(5);
  }
  return toplam / 10;
}

// Doymuş buhar basıncı (kPa), Tetens formülü
float doymusBuharKpa(float t) { return 0.6108f * expf(17.27f * t / (t + 237.3f)); }

Olcum olc() {
  Olcum o;
  o.toprakHam = toprakHamOku();
  o.toprakYuzde = hamdanYuzde(o.toprakHam);

  o.havaSicaklik = dht.readTemperature();
  o.havaNem = dht.readHumidity();

  o.isikHam = isikHamOku();
  float isik = 100.0f * o.isikHam / 4095.0f;
  o.isikYuzde = LDR_TERS ? 100.0f - isik : isik;

  if (!isnan(o.havaSicaklik) && !isnan(o.havaNem))
    o.vpdKpa = doymusBuharKpa(o.havaSicaklik) * (1.0f - o.havaNem / 100.0f);
  return o;
}

// ================= Eğim ve durum makinesi =================
void tamponaEkle(float nem) {
  nemTampon[tamponIndeks] = nem;
  tamponIndeks = (tamponIndeks + 1) % EGIM_PENCERE_OLCUM;
  if (tamponSayi < EGIM_PENCERE_OLCUM) tamponSayi++;
}

void tamponuSifirla() { tamponSayi = 0; tamponIndeks = 0; sonEgim = NAN; }

// En küçük kareler ile eğim (%/saat). En az 1 saatlik veri gerekir.
float nemEgimiHesapla() {
  const float dtSaat = BULUT_ARALIGI_SN / 3600.0f;
  if (tamponSayi * dtSaat < 1.0f) return NAN;
  float sx = 0, sy = 0, sxx = 0, sxy = 0;
  int bas = (tamponIndeks - tamponSayi + EGIM_PENCERE_OLCUM) % EGIM_PENCERE_OLCUM;
  for (int i = 0; i < tamponSayi; i++) {
    float x = i * dtSaat;
    float y = nemTampon[(bas + i) % EGIM_PENCERE_OLCUM];
    sx += x; sy += y; sxx += x * x; sxy += x * y;
  }
  float n = tamponSayi;
  float payda = n * sxx - sx * sx;
  return payda == 0 ? NAN : (n * sxy - sx * sy) / payda;
}

void durumBelirle(Olcum &o) {
  o.nemEgimi = sonEgim;
  if (!isnan(o.nemEgimi) && o.nemEgimi < -0.01f && o.toprakYuzde > ESIK_SULA_YUZDE)
    o.sulaEsigineSaat = (o.toprakYuzde - ESIK_SULA_YUZDE) / -o.nemEgimi;

  if (o.toprakYuzde <= ESIK_SULA_YUZDE) {
    o.durum = SULA;
  } else if (o.toprakYuzde <= ESIK_YAKINDA_YUZDE ||
             (!isnan(o.sulaEsigineSaat) && o.sulaEsigineSaat <= ESIK_YAKINDA_SAAT)) {
    o.durum = YAKINDA_SULA;
  } else {
    o.durum = NORMAL;
  }
}

// ================= LED, buzzer, LCD (internetsiz çalışır) =================
void ledYak(bool r, bool g, bool b) {
  digitalWrite(PIN_LED_R, r ^ RGB_ORTAK_ANOT);
  digitalWrite(PIN_LED_G, g ^ RGB_ORTAK_ANOT);
  digitalWrite(PIN_LED_B, b ^ RGB_ORTAK_ANOT);
}

// Her loop turunda çağrılır: SULA durumunda kırmızı yanıp söner.
void ledGuncelle() {
  if (millis() < sulamaMesajiBitis) { ledYak(0, 0, 1); return; }        // mavi: su geldi
  switch (son.durum) {
    case NORMAL:       ledYak(0, 1, 0); break;                          // yeşil
    case YAKINDA_SULA: ledYak(1, 1, 0); break;                          // sarı
    case SULA:         ledYak((millis() / 500) % 2, 0, 0); break;       // kırmızı, yanıp söner
  }
}

bool sesIzinli() {
  if (!BUZZER_VAR) return false;
  if (DEMO_MODU) return true;
  struct tm t;
  if (!getLocalTime(&t, 10)) return true;  // saat bilinmiyorsa izin ver
  return t.tm_hour >= SESSIZ_BIT_SAAT && t.tm_hour < SESSIZ_BAS_SAAT;
}

void bip(int frekans, int sureMs) {
#if BUZZER_PASIF
  tone(PIN_BUZZER, frekans, sureMs);
  delay(sureMs);
  noTone(PIN_BUZZER);
#else
  (void)frekans;
  digitalWrite(PIN_BUZZER, HIGH);
  delay(sureMs);
  digitalWrite(PIN_BUZZER, LOW);
#endif
  delay(60);
}

void sesYakindaSula() { if (sesIzinli()) bip(1500, 120); }
void sesSula()        { if (sesIzinli()) { bip(2000, 150); bip(2000, 150); bip(2000, 150); } }
void sesSulandi()     { if (sesIzinli()) { bip(1047, 120); bip(1319, 120); bip(1568, 250); } }  // do-mi-sol

void lcdYaz(int satir, const String &metin) {
  if (!lcdVar) return;
  char tampon[17];
  snprintf(tampon, sizeof(tampon), "%-16s", metin.c_str());
  lcd.setCursor(0, satir);
  lcd.print(tampon);
}

// Üst satır: toprak nemi ve durum. Alt satır 3 sn'de bir değişir.
void lcdGuncelle() {
  if (!lcdVar) return;
  if (millis() < sulamaMesajiBitis) {
    lcdYaz(0, "Su geldi!");
    lcdYaz(1, "Tesekkurler :)");
    return;
  }
  lcdYaz(0, "Toprak %" + String(son.toprakYuzde, 0) + " " + DURUM_LCD[son.durum]);
  switch ((millis() / 3000) % 3) {
    case 0: lcdYaz(1, "Hava " + String(son.havaSicaklik, 1) + "C %" + String(son.havaNem, 0)); break;
    case 1: lcdYaz(1, "Isik %" + String(son.isikYuzde, 0) + " VPD " + String(son.vpdKpa, 2)); break;
    case 2:
      if (!isnan(son.sulaEsigineSaat) && son.durum != SULA)
        lcdYaz(1, "Sula: ~" + String(son.sulaEsigineSaat, 0) + " saat");
      else
        lcdYaz(1, WiFi.status() == WL_CONNECTED ? "Bulut: bagli" : "Bulut: yok");
      break;
  }
}

// ================= Ağ =================
String sayi(float v, int basamak = 2) { return isnan(v) ? String("null") : String(v, basamak); }

// Bloklamayan bağlantı: en fazla 30 sn'de bir, kısa deneme. İnternet yoksa yerel işler sürer.
bool wifiHazir(uint32_t zamanAsimiMs = 2000) {
  if (WiFi.status() == WL_CONNECTED) return true;
  if (sonWifiDeneme && millis() - sonWifiDeneme < 30000) return false;
  sonWifiDeneme = millis();
  if (wifiMulti.run(zamanAsimiMs) == WL_CONNECTED) {
    Serial.printf("WiFi baglandi: %s  IP: %s\n", WiFi.SSID().c_str(), WiFi.localIP().toString().c_str());
    configTzTime(SAAT_DILIMI, NTP_SUNUCU);
#if YEREL_SAYFA
    if (!mdnsBasladi && MDNS.begin(YEREL_AD)) {
      MDNS.addService("http", "tcp", 80);
      mdnsBasladi = true;
    }
    Serial.printf("Yerel sayfa: http://%s/  (ya da http://%s.local/)\n",
                  WiFi.localIP().toString().c_str(), YEREL_AD);
#endif
    return true;
  }
  Serial.println("WiFi yok, yerel calismaya devam.");
  return false;
}

// Kopma sebebi: 2/4 etkin nokta hareketsizlikten attı, 8 kart kendisi bıraktı,
// 200/201 etkin nokta görünmüyor (sorun bilgisayarda).
void wifiOlay(WiFiEvent_t olay, WiFiEventInfo_t bilgi) {
  if (olay == ARDUINO_EVENT_WIFI_STA_DISCONNECTED)
    Serial.printf("WiFi koptu, sebep=%d\n", bilgi.wifi_sta_disconnected.reason);
  else if (olay == ARDUINO_EVENT_WIFI_STA_GOT_IP)
    Serial.printf("WiFi IP aldi: %s\n", WiFi.localIP().toString().c_str());
}

void wifiAyarla() {
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);         // modem uykusu kapalı: etkin nokta kartı sessiz sanıp atmasın
  WiFi.setAutoReconnect(true);
}

// Bağlıysa ağ geçidine 2 baytlık UDP paketi (9: discard portu, cevap beklenmez); kopuksa yeniden dene.
void canliTut() {
  if (WiFi.status() != WL_CONNECTED) { wifiHazir(); return; }
  udp.beginPacket(WiFi.gatewayIP(), 9);
  udp.write((const uint8_t *)"bc", 2);
  udp.endPacket();
}

void durumSatiri(int tsKod) {
  if (WiFi.status() == WL_CONNECTED)
    Serial.printf("WiFi: bagli '%s' rssi=%d IP=%s", WiFi.SSID().c_str(), WiFi.RSSI(),
                  WiFi.localIP().toString().c_str());
  else
    Serial.print("WiFi: yok");
  Serial.printf(" | ThingSpeak: %d | ardisik hata: %d | bellek: %u KB (en buyuk blok %u KB)\n", tsKod,
                ardisikHata, ESP.getFreeHeap() / 1024, ESP.getMaxAllocHeap() / 1024);
}

// Not: setInsecure() sertifika doğrulamasını atlar. Ders projesi için yeterli;
// gerçek bir üründe sunucu sertifikası doğrulanmalı.
int httpsIstek(const String &yontem, const String &url, const String &govde, const char *icerikTuru,
               const String &ekBaslik1 = "", const String &ekDeger1 = "",
               const String &ekBaslik2 = "", const String &ekDeger2 = "") {
  WiFiClientSecure istemci;
  istemci.setInsecure();
  HTTPClient http;
  http.setTimeout(10000);
  if (!http.begin(istemci, url)) return -1;
  if (icerikTuru) http.addHeader("Content-Type", icerikTuru);
  if (ekBaslik1.length()) http.addHeader(ekBaslik1, ekDeger1);
  if (ekBaslik2.length()) http.addHeader(ekBaslik2, ekDeger2);
  int kod = http.sendRequest(yontem.c_str(), govde);
  if (kod < 200 || kod >= 300) Serial.printf("HTTP %d: %s\n", kod, http.getString().c_str());
  http.end();
  return kod;
}

// Alan sırası: 1 toprak, 2 hava sıcaklığı, 3 hava nemi, 4 ışık, 5 ve 6 boş (eskiden MLX), 7 VPD, 8 durum.
// HTTP kodunu döndürür; < 0 bağlantı/zaman aşımı hatası, 0 gönderilmedi (anahtar yok).
int thingspeakGonder(const Olcum &o) {
  if (strlen(THINGSPEAK_YAZMA_ANAHTARI) == 0) { Serial.println("ThingSpeak: anahtar yok, atlandi"); return 0; }
  String g = "api_key=" + String(THINGSPEAK_YAZMA_ANAHTARI);
  if (!isnan(o.toprakYuzde)) g += "&field1=" + sayi(o.toprakYuzde, 1);
  if (!isnan(o.havaSicaklik)) g += "&field2=" + sayi(o.havaSicaklik);
  if (!isnan(o.havaNem)) g += "&field3=" + sayi(o.havaNem, 1);
  if (!isnan(o.isikYuzde)) g += "&field4=" + sayi(o.isikYuzde, 1);
  if (!isnan(o.vpdKpa)) g += "&field7=" + sayi(o.vpdKpa, 3);
  g += "&field8=" + String((int)o.durum);
  int kod = httpsIstek("POST", "https://api.thingspeak.com/update", g, "application/x-www-form-urlencoded");
  sonThingspeakKod = kod;
  return kod;
}

// yaprak_sicaklik ve delta_t gönderilmez; şemada boş (null) kalır.
// Ölçülemeyen değer (NaN) "null" olarak gider (sayi()).
// Sadece apikey başlığı: publishable anahtar JWT değildir, Authorization: Bearer ile gönderilmez.
// Prefer: return=minimal -> sunucu eklenen satırı geri göndermez (201, gövde boş).
void supabaseGonder(const Olcum &o) {
  if (strlen(SUPABASE_ANON_ANAHTAR) == 0) { Serial.println("Supabase: anahtar yok, atlandi"); return; }
  String j = "{";
  j += "\"toprak_ham\":" + String(o.toprakHam);
  j += ",\"toprak_yuzde\":" + sayi(o.toprakYuzde, 1);
  j += ",\"hava_sicaklik\":" + sayi(o.havaSicaklik);
  j += ",\"hava_nem\":" + sayi(o.havaNem, 1);
  j += ",\"isik_ham\":" + String(o.isikHam);
  j += ",\"isik_yuzde\":" + sayi(o.isikYuzde, 1);
  j += ",\"vpd_kpa\":" + sayi(o.vpdKpa, 3);
  j += ",\"nem_egimi\":" + sayi(o.nemEgimi, 3);
  j += ",\"durum\":" + String((int)o.durum);
  j += ",\"wifi_rssi\":" + String(o.rssi);
  j += ",\"demo\":" + String(DEMO_MODU ? "true" : "false");
  j += "}";
  int kod = httpsIstek("POST", String(SUPABASE_URL) + "/rest/v1/olcumler", j, "application/json",
                       "apikey", SUPABASE_ANON_ANAHTAR,
                       "Prefer", "return=minimal");
  sonSupabaseKod = kod;
  Serial.printf("Supabase: %d\n", kod);
}

// Blynk HTTP API (BLYNK_SUNUCU). Sanal pinler: V0 toprak, V1 hava sıcaklığı, V2 hava nemi,
// V3 ışık, V4 VPD (kPa), V5 boş, V6 durum.
// Olay kodları ("yakinda_sula", "sula", "sulandi") Blynk şablonunda tanımlanmalı.
void blynkOlay(const char *kod) {
  String e = "https://" BLYNK_SUNUCU "/external/api/logEvent?token=" + String(BLYNK_TOKEN) + "&code=" + kod;
  Serial.printf("Blynk olay %s: %d\n", kod, httpsIstek("GET", e, "", nullptr));
}

// Ölçülemeyen değer (NaN) Blynk'e gönderilmez; "null" sayısal datastream'de hata verir, pin eski değerde kalır.
void blynkPin(String &u, int pin, float v, int basamak) {
  if (!isnan(v)) u += "&V" + String(pin) + "=" + String(v, basamak);
}

void blynkGonder(const Olcum &o) {
  String u = "https://" BLYNK_SUNUCU "/external/api/batch/update?token=" + String(BLYNK_TOKEN);
  blynkPin(u, 0, o.toprakYuzde, 1);
  blynkPin(u, 1, o.havaSicaklik, 2);
  blynkPin(u, 2, o.havaNem, 1);
  blynkPin(u, 3, o.isikYuzde, 1);
  blynkPin(u, 4, o.vpdKpa, 2);
  u += "&V6=" + String((int)o.durum);
  Serial.printf("Blynk: %d\n", httpsIstek("GET", u, "", nullptr));
}

// Başarısız sayılan: WiFi yok ya da ThingSpeak'e ulaşılamadı (kod < 0). 4xx/5xx sayılmaz, ağ çalışıyordur.
void gonderimSonucu(bool gitti, const Olcum &o) {
  if (gitti) {
    if (ardisikHata) Serial.println("Gonderim duzeldi.");
    ardisikHata = 0;
    return;
  }
  ardisikHata++;
  if (ardisikHata < GONDERIM_HATA_LIMITI) return;

  Serial.printf("Gonderim %d kez basarisiz -> WiFi yeniden baslatiliyor\n", ardisikHata);
  WiFi.disconnect(true);
  delay(1000);
  wifiAyarla();
  sonWifiDeneme = 0;
  if (wifiHazir(15000)) {
    int kod = HEDEF_THINGSPEAK ? thingspeakGonder(o) : 0;
    durumSatiri(kod);
    if (kod >= 0) { Serial.println("WiFi yeniden baslatma ise yaradi."); ardisikHata = 0; return; }
  }
  if (millis() >= YENIDEN_BASLAMA_MIN_DK * 60000UL) {
    Serial.println("Olmadi -> kart yeniden basliyor (ESP.restart)");
    delay(200);
    ESP.restart();
  }
  Serial.printf("Kart %d dk once acildi, ESP.restart ertelendi.\n", YENIDEN_BASLAMA_MIN_DK);
}

void bulutaGonder(Olcum o) {
  if (!wifiHazir()) {
    durumSatiri(0);
    gonderimSonucu(false, o);
    return;
  }
  o.rssi = WiFi.RSSI();
  int tsKod = HEDEF_THINGSPEAK ? thingspeakGonder(o) : 0;
  if (HEDEF_SUPABASE) supabaseGonder(o);
  if (HEDEF_BLYNK) blynkGonder(o);
  durumSatiri(tsKod);
  gonderimSonucu(tsKod >= 0, o);
}

// ================= Yerel sayfa =================
// Sadece okuma: ayar değiştirmez, karta komut vermez. Bulut olmadan da (aynı ağda) çalışır.
static const char YEREL_HTML[] PROGMEM = R"HTML(<!doctype html><html lang="tr"><head>
<meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Barış Çiçeği</title>
<style>
body{font-family:system-ui,sans-serif;margin:0;padding:16px;background:#f4f6f3;color:#1d2a1f}
h1{font-size:20px;margin:0 0 12px}
#durum{border-radius:12px;padding:16px;color:#fff;font-size:22px;font-weight:600;margin-bottom:12px}
.d0{background:#2e7d32}.d1{background:#c49000}.d2{background:#c62828}.dx{background:#777}
.izgara{display:grid;grid-template-columns:1fr 1fr;gap:8px}
.k{background:#fff;border-radius:10px;padding:10px}.k b{display:block;font-size:22px}
.k span{font-size:13px;color:#566}
small{display:block;margin-top:12px;color:#667;line-height:1.5}
</style></head><body>
<h1>Barış Çiçeği</h1>
<div id="durum" class="dx">yükleniyor…</div>
<div class="izgara">
<div class="k"><span>Toprak nemi</span><b id="toprak">-</b></div>
<div class="k"><span>Hava</span><b id="hava">-</b></div>
<div class="k"><span>Hava nemi</span><b id="nem">-</b></div>
<div class="k"><span>Işık</span><b id="isik">-</b></div>
<div class="k"><span>VPD</span><b id="vpd">-</b></div>
<div class="k"><span>Nem eğimi</span><b id="egim">-</b></div>
</div>
<small id="alt"></small>
<script>
const AD=["NORMAL","YAKINDA SULA","SULA"];
const f=(v,b,s)=>v===null?"-":v.toFixed(b)+s;
async function yenile(){
 try{
  const d=await (await fetch("/veri",{cache:"no-store"})).json();
  const e=document.getElementById("durum");
  e.className="d"+d.durum;
  e.textContent=AD[d.durum]+(d.sula_esigine_saat!==null&&d.durum<2?" · SULA eşiğine ~"+d.sula_esigine_saat.toFixed(0)+" sa":"");
  toprak.textContent=f(d.toprak_yuzde,0," %");
  hava.textContent=f(d.hava_sicaklik,1," °C");
  nem.textContent=f(d.hava_nem,0," %");
  isik.textContent=f(d.isik_yuzde,0," %");
  vpd.textContent=f(d.vpd_kpa,2," kPa");
  egim.textContent=f(d.nem_egimi,2," %/sa");
  alt.innerHTML="Son ölçüm: "+d.zaman+"<br>WiFi: "+d.wifi+" ("+d.rssi+" dBm)<br>ThingSpeak: "+d.thingspeak+" · Supabase: "+d.supabase+"<br>Açık kalma: "+Math.floor(d.calisma_sn/60)+" dk"+(d.demo?" · DEMO":"");
 }catch(x){document.getElementById("durum").className="dx";durum.textContent="Karta ulaşılamıyor";}
}
yenile();setInterval(yenile,10000);
</script></body></html>)HTML";

void yerelSayfa() { sunucu.send_P(200, "text/html; charset=utf-8", YEREL_HTML); }

void yerelVeri() {
  String j = "{";
  j += "\"zaman\":\"" + String(sonOlcumZamani) + "\"";
  j += ",\"toprak_ham\":" + String(son.toprakHam);
  j += ",\"toprak_yuzde\":" + sayi(son.toprakYuzde, 1);
  j += ",\"hava_sicaklik\":" + sayi(son.havaSicaklik);
  j += ",\"hava_nem\":" + sayi(son.havaNem, 1);
  j += ",\"isik_ham\":" + String(son.isikHam);
  j += ",\"isik_yuzde\":" + sayi(son.isikYuzde, 1);
  j += ",\"vpd_kpa\":" + sayi(son.vpdKpa, 3);
  j += ",\"nem_egimi\":" + sayi(son.nemEgimi, 3);
  j += ",\"sula_esigine_saat\":" + sayi(son.sulaEsigineSaat, 1);
  j += ",\"durum\":" + String((int)son.durum);
  j += ",\"wifi\":\"" + WiFi.SSID() + "\"";
  j += ",\"rssi\":" + String(WiFi.RSSI());
  j += ",\"thingspeak\":" + String(sonThingspeakKod);
  j += ",\"supabase\":" + String(sonSupabaseKod);
  j += ",\"calisma_sn\":" + String(millis() / 1000);
  j += ",\"demo\":" + String(DEMO_MODU ? "true" : "false");
  j += "}";
  sunucu.sendHeader("Cache-Control", "no-store");
  sunucu.send(200, "application/json", j);
}

// ================= Yazdırma =================
void yazdir(const Olcum &o) {
  struct tm t;
  char zaman[20] = "saat yok";
  if (getLocalTime(&t, 10)) strftime(zaman, sizeof(zaman), "%d.%m %H:%M:%S", &t);
  strncpy(sonOlcumZamani, zaman, sizeof(sonOlcumZamani) - 1);
  Serial.printf("[%s] toprak ham=%d (%%%.1f)  hava=%.1fC %%%.0f  isik ham=%d (%%%.0f)  VPD=%.2f  egim=%.2f%%/sa  -> %s\n",
                zaman, o.toprakHam, o.toprakYuzde, o.havaSicaklik, o.havaNem, o.isikHam, o.isikYuzde,
                o.vpdKpa, o.nemEgimi, DURUM_ADI[o.durum]);
}

void i2cTara() {
  Serial.print("I2C cihazlari:");
  for (uint8_t a = 1; a < 127; a++) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) Serial.printf(" 0x%02X", a);
  }
  Serial.println("  (LCD=0x27 ya da 0x3F)");
}

// ================= Yerel tur: ölç, karar ver, göster =================
void yerelTur() {
  son = olc();

  // Sulama algılama: iki yerel ölçüm arasında ani artış
  bool sulandi = !isnan(oncekiYerelNem) && son.toprakYuzde - oncekiYerelNem >= SULAMA_ALGILAMA_ARTIS;
  oncekiYerelNem = son.toprakYuzde;
  if (sulandi) {
    Serial.println(">>> Sulama algilandi, yeni dongu.");
    tamponuSifirla();
    sulamaMesajiBitis = millis() + 8000;
  }

  durumBelirle(son);
  yazdir(son);

  if (sulandi) {
    lcdGuncelle();
    ledGuncelle();
    sesSulandi();
#if !TEST_MODU
    if (HEDEF_BLYNK && wifiHazir()) blynkOlay("sulandi");
    sonBulut = 0;  // grafikte sıçrama hemen görünsün diye hemen gönder
#endif
  } else if (son.durum != oncekiDurum && !ilkTur) {
    if (son.durum == YAKINDA_SULA) sesYakindaSula();
    if (son.durum == SULA) { sesSula(); sonHatirlatma = millis(); }
#if !TEST_MODU
    if (HEDEF_BLYNK && son.durum != NORMAL && wifiHazir())
      blynkOlay(son.durum == SULA ? "sula" : "yakinda_sula");
#endif
  } else if (son.durum == SULA && millis() - sonHatirlatma >= SULA_HATIRLATMA_DK * 60000UL) {
    sesSula();
    sonHatirlatma = millis();
  }
  oncekiDurum = son.durum;
  ilkTur = false;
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
  Serial.begin(115200);
  delay(500);
  esp_reset_reason_t sebep = esp_reset_reason();
  Serial.println("\nBaris Cicegi sensor karti basliyor");
  Serial.printf("Acilis sebebi: %s (%d)\n", acilisSebebi(sebep), (int)sebep);

  pinMode(PIN_TOPRAK_VCC, OUTPUT);
  digitalWrite(PIN_TOPRAK_VCC, LOW);
  pinMode(PIN_BUZZER, OUTPUT);
  digitalWrite(PIN_BUZZER, LOW);
  pinMode(PIN_LED_R, OUTPUT);
  pinMode(PIN_LED_G, OUTPUT);
  pinMode(PIN_LED_B, OUTPUT);
  ledYak(0, 0, 0);
  analogReadResolution(12);
  analogSetPinAttenuation(PIN_TOPRAK_AO, ADC_11db);
  analogSetPinAttenuation(PIN_LDR, ADC_11db);

  dht.begin();

#if LCD_VAR
  Wire.begin(PIN_SDA, PIN_SCL);
  i2cTara();
  Wire.beginTransmission(LCD_ADRES);
  lcdVar = Wire.endTransmission() == 0;
  if (lcdVar) {
    lcd.init();
    lcd.backlight();
    lcdYaz(0, "Baris Cicegi");
    lcdYaz(1, DEMO_MODU ? "DEMO modu" : "Basliyor...");
  } else {
    Serial.println("LCD bulunamadi, LCD_ADRES'i kontrol et.");
  }
#endif

  // Açılış testi: LED renkleri ve kısa bip, sunumda her şeyin çalıştığını gösterir.
  // Kart ağ sorunu yüzünden kendini yeniden başlattıysa atlanır (gece ötmesin).
  if (sebep != ESP_RST_SW) {
    ledYak(1, 0, 0); delay(250); ledYak(0, 1, 0); delay(250); ledYak(0, 0, 1); delay(250); ledYak(0, 0, 0);
    if (BUZZER_VAR) bip(1500, 80);
  }

#if !TEST_MODU
  WiFi.onEvent(wifiOlay);
  wifiAyarla();
  wifiMulti.addAP(WIFI1_AD, WIFI1_SIFRE);
  wifiMulti.addAP(WIFI2_AD, WIFI2_SIFRE);
#if YEREL_SAYFA
  sunucu.on("/", yerelSayfa);
  sunucu.on("/veri", yerelVeri);
  sunucu.begin();
#endif
  wifiHazir();
#endif
}

void loop() {
#if TEST_MODU
  yerelTur();
  lcdGuncelle();
  ledGuncelle();
  delay(2000);
#else
  if (sonYerel == 0 || millis() - sonYerel >= YEREL_ARALIK_SN * 1000UL) {
    sonYerel = millis();
    yerelTur();
  }
  if (sonBulut == 0 || millis() - sonBulut >= BULUT_ARALIGI_SN * 1000UL) {
    sonBulut = millis();
    if (sonBulut == 0) sonBulut = 1;
    tamponaEkle(son.toprakYuzde);
    sonEgim = nemEgimiHesapla();
    son.nemEgimi = sonEgim;
    bulutaGonder(son);
  }
  if (millis() - sonCanliTut >= WIFI_CANLI_TUT_SN * 1000UL) {
    sonCanliTut = millis();
    canliTut();
  }
  static unsigned long sonEkran = 0;
  if (millis() - sonEkran >= 250) {
    sonEkran = millis();
    lcdGuncelle();
  }
  ledGuncelle();
#if YEREL_SAYFA
  sunucu.handleClient();
#endif
  delay(20);
#endif
}
