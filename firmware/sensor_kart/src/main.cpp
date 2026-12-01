// Barış Çiçeği su stresi izleme - sensör kartı (ESP32 DevKit V1)
// Ölçer: toprak nemi (HW-080/HW-103), hava sıcaklığı ve nemi (DHT22),
//        ışık (LDR modülü), yaprak sıcaklığı (MLX90614 / GY-906).
// Gösterir (buluttan bağımsız): 16x2 I2C LCD, RGB LED, buzzer.
// Gönderir: ThingSpeak, Supabase, Blynk (config.h'den açılıp kapatılır).
//
// İki zamanlayıcı var:
//   yerel  (YEREL_ARALIK_SN): ölç, durumu belirle, LCD/LED/buzzer, sulama algıla. İnternet gerekmez.
//   bulut  (BULUT_ARALIGI_SN): eğim tamponuna ekle, buluta gönder (WiFi varsa).

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiMulti.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <Wire.h>
#include <DHT.h>
#include <Adafruit_MLX90614.h>
#include <LiquidCrystal_I2C.h>
#include <math.h>
#include <time.h>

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
  float yaprakSicaklik = NAN;
  float deltaT = NAN;     // yaprak - hava
  float vpdKpa = NAN;     // havanın kurutma gücü
  float nemEgimi = NAN;   // %/saat, son 6 saat
  float sulaEsigineSaat = NAN;
  Durum durum = NORMAL;
  int rssi = 0;
};

DHT dht(PIN_DHT, DHT22);
Adafruit_MLX90614 mlx;
LiquidCrystal_I2C lcd(LCD_ADRES, 16, 2);
bool mlxVar = false, lcdVar = false;
WiFiMulti wifiMulti;

Olcum son;                       // en son yerel ölçüm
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

  if (mlxVar) {
    double t = mlx.readObjectTempC();
    if (!isnan(t) && t > -20 && t < 80) o.yaprakSicaklik = t;
  }
  if (!isnan(o.yaprakSicaklik) && !isnan(o.havaSicaklik)) o.deltaT = o.yaprakSicaklik - o.havaSicaklik;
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
  switch ((millis() / 3000) % 4) {
    case 0: lcdYaz(1, "Hava " + String(son.havaSicaklik, 1) + "C %" + String(son.havaNem, 0)); break;
    case 1: lcdYaz(1, "Yaprak " + String(son.yaprakSicaklik, 1) + "C"); break;
    case 2: lcdYaz(1, "dT " + String(son.deltaT, 1) + "C Isik %" + String(son.isikYuzde, 0)); break;
    case 3:
      if (!isnan(son.sulaEsigineSaat) && son.durum != SULA)
        lcdYaz(1, "Sula: ~" + String(son.sulaEsigineSaat, 0) + " saat");
      else
        lcdYaz(1, WiFi.status() == WL_CONNECTED ? "Bulut: bagli" : "Bulut: yok");
      break;
  }
}

// ================= Ağ =================
String sayi(float v, int basamak = 2) { return isnan(v) ? String("null") : String(v, basamak); }

// Bloklamayan bağlantı: en fazla 30 sn'de bir, 2 sn deneme. İnternet yoksa yerel işler sürer.
bool wifiHazir() {
  if (WiFi.status() == WL_CONNECTED) return true;
  if (sonWifiDeneme && millis() - sonWifiDeneme < 30000) return false;
  sonWifiDeneme = millis();
  if (wifiMulti.run(2000) == WL_CONNECTED) {
    Serial.printf("WiFi baglandi: %s  IP: %s\n", WiFi.SSID().c_str(), WiFi.localIP().toString().c_str());
    configTzTime(SAAT_DILIMI, NTP_SUNUCU);
    return true;
  }
  Serial.println("WiFi yok, yerel calismaya devam.");
  return false;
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

void thingspeakGonder(const Olcum &o) {
  String g = "api_key=" + String(THINGSPEAK_YAZMA_ANAHTARI);
  if (!isnan(o.toprakYuzde)) g += "&field1=" + sayi(o.toprakYuzde, 1);
  if (!isnan(o.havaSicaklik)) g += "&field2=" + sayi(o.havaSicaklik);
  if (!isnan(o.havaNem)) g += "&field3=" + sayi(o.havaNem, 1);
  if (!isnan(o.isikYuzde)) g += "&field4=" + sayi(o.isikYuzde, 1);
  if (!isnan(o.yaprakSicaklik)) g += "&field5=" + sayi(o.yaprakSicaklik);
  if (!isnan(o.deltaT)) g += "&field6=" + sayi(o.deltaT);
  if (!isnan(o.vpdKpa)) g += "&field7=" + sayi(o.vpdKpa, 3);
  g += "&field8=" + String((int)o.durum);
  int kod = httpsIstek("POST", "https://api.thingspeak.com/update", g, "application/x-www-form-urlencoded");
  Serial.printf("ThingSpeak: %d\n", kod);
}

void supabaseGonder(const Olcum &o) {
  String j = "{";
  j += "\"toprak_ham\":" + String(o.toprakHam);
  j += ",\"toprak_yuzde\":" + sayi(o.toprakYuzde, 1);
  j += ",\"hava_sicaklik\":" + sayi(o.havaSicaklik);
  j += ",\"hava_nem\":" + sayi(o.havaNem, 1);
  j += ",\"isik_ham\":" + String(o.isikHam);
  j += ",\"isik_yuzde\":" + sayi(o.isikYuzde, 1);
  j += ",\"yaprak_sicaklik\":" + sayi(o.yaprakSicaklik);
  j += ",\"delta_t\":" + sayi(o.deltaT);
  j += ",\"vpd_kpa\":" + sayi(o.vpdKpa, 3);
  j += ",\"nem_egimi\":" + sayi(o.nemEgimi, 3);
  j += ",\"durum\":" + String((int)o.durum);
  j += ",\"wifi_rssi\":" + String(o.rssi);
  j += ",\"demo\":" + String(DEMO_MODU ? "true" : "false");
  j += "}";
  int kod = httpsIstek("POST", String(SUPABASE_URL) + "/rest/v1/olcumler", j, "application/json",
                       "apikey", SUPABASE_ANON_ANAHTAR,
                       "Authorization", String("Bearer ") + SUPABASE_ANON_ANAHTAR);
  Serial.printf("Supabase: %d\n", kod);
}

// Blynk HTTP API. Sanal pinler: V0 toprak, V1 hava sıcaklığı, V2 hava nemi,
// V3 ışık, V4 yaprak sıcaklığı, V5 deltaT, V6 durum.
// Olay kodları ("yakinda_sula", "sula", "sulandi") Blynk şablonunda tanımlanmalı.
void blynkOlay(const char *kod) {
  String e = "https://blynk.cloud/external/api/logEvent?token=" + String(BLYNK_TOKEN) + "&code=" + kod;
  Serial.printf("Blynk olay %s: %d\n", kod, httpsIstek("GET", e, "", nullptr));
}

void blynkGonder(const Olcum &o) {
  String u = "https://blynk.cloud/external/api/batch/update?token=" + String(BLYNK_TOKEN);
  u += "&V0=" + sayi(o.toprakYuzde, 1) + "&V1=" + sayi(o.havaSicaklik) + "&V2=" + sayi(o.havaNem, 1);
  u += "&V3=" + sayi(o.isikYuzde, 1) + "&V4=" + sayi(o.yaprakSicaklik) + "&V5=" + sayi(o.deltaT);
  u += "&V6=" + String((int)o.durum);
  Serial.printf("Blynk: %d\n", httpsIstek("GET", u, "", nullptr));
}

void bulutaGonder(Olcum o) {
  if (!wifiHazir()) return;
  o.rssi = WiFi.RSSI();
  if (HEDEF_THINGSPEAK) thingspeakGonder(o);
  if (HEDEF_SUPABASE) supabaseGonder(o);
  if (HEDEF_BLYNK) blynkGonder(o);
}

// ================= Yazdırma =================
void yazdir(const Olcum &o) {
  struct tm t;
  char zaman[20] = "saat yok";
  if (getLocalTime(&t, 10)) strftime(zaman, sizeof(zaman), "%d.%m %H:%M:%S", &t);
  Serial.printf("[%s] toprak ham=%d (%%%.1f)  hava=%.1fC %%%.0f  isik ham=%d (%%%.0f)  yaprak=%.2fC  dT=%.2f  VPD=%.2f  egim=%.2f%%/sa  -> %s\n",
                zaman, o.toprakHam, o.toprakYuzde, o.havaSicaklik, o.havaNem, o.isikHam, o.isikYuzde,
                o.yaprakSicaklik, o.deltaT, o.vpdKpa, o.nemEgimi, DURUM_ADI[o.durum]);
}

void i2cTara() {
  Serial.print("I2C cihazlari:");
  for (uint8_t a = 1; a < 127; a++) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) Serial.printf(" 0x%02X", a);
  }
  Serial.println("  (MLX90614=0x5A, LCD=0x27 ya da 0x3F)");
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
void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("\nBaris Cicegi sensor karti basliyor");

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
  Wire.begin(PIN_SDA, PIN_SCL);
  i2cTara();
  mlxVar = mlx.begin();
  Serial.println(mlxVar ? "MLX90614 bulundu." : "MLX90614 BULUNAMADI, SDA/SCL kablolarini kontrol et.");

#if LCD_VAR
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

  // Açılış testi: LED renkleri ve kısa bip, sunumda her şeyin çalıştığını gösterir
  ledYak(1, 0, 0); delay(250); ledYak(0, 1, 0); delay(250); ledYak(0, 0, 1); delay(250); ledYak(0, 0, 0);
  if (BUZZER_VAR) bip(1500, 80);

#if !TEST_MODU
  WiFi.mode(WIFI_STA);
  wifiMulti.addAP(WIFI1_AD, WIFI1_SIFRE);
  wifiMulti.addAP(WIFI2_AD, WIFI2_SIFRE);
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
  static unsigned long sonEkran = 0;
  if (millis() - sonEkran >= 250) {
    sonEkran = millis();
    lcdGuncelle();
  }
  ledGuncelle();
  delay(20);
#endif
}
