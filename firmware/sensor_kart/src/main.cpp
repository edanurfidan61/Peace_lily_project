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
// Ağ dayanıklılığı:
//   - Modem uykusu kapalı, bağlıyken WIFI_CANLI_TUT_SN'de bir ağ geçidine küçük UDP paketi.
//   - Çekirdeğin otomatik yeniden bağlanması kapalı (taramayı engelliyor, eski BSSID'yi arıyordu).
//     wifiBakim() bağlantı yokken WIFI_DENEME_ARALIK_SN'de bir: disconnect, arka planda tarama,
//     kayıtlı ağların en güçlüsüne BSSID/kanal sabitlemeden begin. Hiçbir adım loop'u bekletmez.
//   - WIFI_RESTART_DK bağlantı yoksa ESP.restart; art arda ikinci ve sonrakiler açılıştan
//     WIFI_RESTART_ARA_DK sonra (ağ hiç yoksa 5 dk'da bir yeniden başlamasın).
//   - WiFi bağlı ama ThingSpeak'e art arda GONDERIM_HATA_LIMITI kez ulaşılamazsa WiFi yeniden
//     başlatılır, o da olmazsa kart yeniden başlar (açılıştan YENIDEN_BASLAMA_MIN_DK sonra).
//   - Donanım watchdog'u (WDT_SN): loop takılırsa kart yeniden başlar.
//   - Eğim tamponu ve restart sayacı RTC belleğinde: ESP.restart/watchdog'dan sağ çıkar, fiş çekilince silinir.

#include <Arduino.h>
#include <WiFi.h>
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
#include <esp_task_wdt.h>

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
WiFiUDP udp;
int ardisikHata = 0;             // art arda başarısız gönderim (WiFi bağlıyken HTTP kodu < 0)
unsigned long sonCanliTut = 0;
WebServer sunucu(80);
bool mdnsBasladi = false;

// Kayıtlı ağlar (secrets.h)
struct KayitliAg { const char *ad; const char *sifre; };
const KayitliAg AGLAR[] = {{WIFI1_AD, WIFI1_SIFRE}, {WIFI2_AD, WIFI2_SIFRE}};
const int AG_SAYISI = sizeof(AGLAR) / sizeof(AGLAR[0]);

// Bloklamayan yeniden bağlanma durumu (wifiBakim)
enum WifiAsama : uint8_t { WIFI_BEKLE, WIFI_KESILIYOR, WIFI_TARAMA, WIFI_BAGLANIYOR };
WifiAsama wifiAsama = WIFI_BEKLE;
int denenenIndeks = 0;                   // AGLAR içinde denenen ağ
bool hizliTekrar = false;                // tarama düştüyse sonraki deneme WIFI_TARAMA_TEKRAR_SN sonra
bool girisTekrarYapildi = false;         // etkin nokta girişi reddettiyse aynı denemede bir kez daha
unsigned long girisTekrarZamani = 0;     // 0: bekleyen tekrar yok
bool wifiBagliydi = false;               // loop'un son gördüğü durum
unsigned long sonWifiBagli = 0;          // son bağlı görüldüğü an (ya da açılış)
unsigned long wifiAsamaBaslangic = 0;    // tarama ya da bağlanma ne zaman başladı
unsigned long sonWifiYokRaporu = 0;
uint32_t wifiDenemeNo = 0;
const char *denenenAg = "";
volatile uint8_t sonKopmaSebebi = 0;     // olay görevinden yazılır
volatile bool olayBagli = false;         // olay görevine göre IP alınmış mı

// RTC belleği: ESP.restart, watchdog ve çökmeden sağ çıkar; fiş çekilince (POWERON) geçersiz sayılır.
const uint32_t RTC_IMZA = 0xBC1C0000u + EGIM_PENCERE_OLCUM;
RTC_NOINIT_ATTR uint32_t rtcImza;
RTC_NOINIT_ATTR uint32_t wifiRestartSayisi;   // bağlanamadığı için art arda kaç kez yeniden başladı
RTC_NOINIT_ATTR float nemTampon[EGIM_PENCERE_OLCUM];
RTC_NOINIT_ATTR int tamponSayi, tamponIndeks;

Olcum son;                       // en son yerel ölçüm
char sonOlcumZamani[20] = "-";   // son yerel ölçümün saati (yerel sayfa için)
int sonThingspeakKod = 0, sonSupabaseKod = 0;
float sonEgim = NAN;
float oncekiYerelNem = NAN;
Durum oncekiDurum = NORMAL;
unsigned long sonYerel = 0, sonBulut = 0, sonWifiDeneme = 0, sonHatirlatma = 0;
bool bekleyenGonderim = false;   // gönderim zamanı WiFi yokken geldi; bağlantı gelince son ölçüm gönderilir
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
  // 7 Aralık kararı (Edanur): DHT22 bazen tamamen sıfır veri döndürüyor ve sağlama toplamından geçiyor.
  // Sıcaklık tam 0.0 ve nem tam %0 birlikte gelirse ölçülemedi (NaN) sayılır; bağıl nem %0 odada gerçek olamaz.
  if (o.havaSicaklik == 0.0f && o.havaNem == 0.0f) {
    Serial.println("DHT: 0.0C %0 geldi, olculemedi (NaN) sayildi");
    o.havaSicaklik = NAN;
    o.havaNem = NAN;
  }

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

bool wifiBagli() { return WiFi.status() == WL_CONNECTED; }

// Kopma sebebinin Türkçe açıklaması (seri ekran için).
const char *sebepAciklama(uint8_t s) {
  switch (s) {
    case 2: case 4:  return "etkin nokta hareketsizlikten atti";
    case 3:          return "etkin nokta kapandi ya da karti atti";
    case 8:          return "kart kendisi birakti";
    case 15: case 204: return "el sikisma zaman asimi (sifre ya da zayif sinyal)";
    case 200:        return "etkin noktanin sinyali kayboldu (kapandi ya da uzak)";
    case 201:        return "etkin nokta gorunmuyor";
    case 202:        return "kimlik dogrulama basarisiz (sifre?)";
    case 203:        return "baglanma reddedildi";
    default:         return "";
  }
}

// Olay görevinde çalışır: sadece kaydeder ve yazar, bağlanma işi wifiBakim()'de.
// Bağlıyken gelen kopma yazılır; deneme sırasındaki sebepler deneme sonucuyla birlikte yazılır.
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
  WiFi.setAutoReconnect(false);  // yeniden bağlanmayı wifiBakim() yapar (çekirdeğinki taramayı engelliyordu)
}

void wifiBaglandi() {
  Serial.printf("WiFi baglandi: '%s' rssi=%d IP=%s", WiFi.SSID().c_str(), WiFi.RSSI(),
                WiFi.localIP().toString().c_str());
  if (wifiDenemeNo) Serial.printf(" (deneme #%u, %lu sn)", wifiDenemeNo, (millis() - wifiAsamaBaslangic) / 1000);
  Serial.println();
  // İnternet çıkışı sorunlarını ayırt etmek için: etkin noktanın verdiği ağ geçidi ve DNS.
  Serial.printf("Ag gecidi=%s DNS=%s\n", WiFi.gatewayIP().toString().c_str(), WiFi.dnsIP(0).toString().c_str());
  wifiDenemeNo = 0;
  wifiRestartSayisi = 0;
  configTzTime(SAAT_DILIMI, NTP_SUNUCU);
#if YEREL_SAYFA
  if (!mdnsBasladi && MDNS.begin(YEREL_AD)) {
    MDNS.addService("http", "tcp", 80);
    mdnsBasladi = true;
  }
  Serial.printf("Yerel sayfa: http://%s/  (ya da http://%s.local/)\n",
                WiFi.localIP().toString().c_str(), YEREL_AD);
#endif
}

void wifiDenemeBitti(const char *sonuc, bool sebepYaz = false) {
  uint8_t s = sonKopmaSebebi;
  Serial.printf("WiFi deneme #%u '%s': %s", wifiDenemeNo, denenenAg, sonuc);
  if (sebepYaz && s)
    Serial.printf(" (sebep=%d %s %s)", s, WiFi.disconnectReasonName((wifi_err_reason_t)s), sebepAciklama(s));
  Serial.println();
  wifiAsama = WIFI_BEKLE;
}

// Her loop turunda çağrılır, hiçbir adımda beklemez.
// Bağlantı yoksa WIFI_DENEME_ARALIK_SN'de bir: disconnect -> WIFI_KESME_BEKLEME_MS -> arka planda tarama
// -> en güçlü kayıtlı ağa begin -> sonuç WIFI_BAGLANMA_BEKLEME_SN boyunca her turda kontrol edilir.
// Tarama düşerse sonraki deneme WIFI_TARAMA_TEKRAR_SN sonra.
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
      unsigned long ara = hizliTekrar ? WIFI_TARAMA_TEKRAR_SN * 1000UL : WIFI_DENEME_ARALIK_SN * 1000UL;
      if (sonWifiDeneme == 0 || simdi - sonWifiDeneme >= ara) {
        sonWifiDeneme = simdi ? simdi : 1;
        hizliTekrar = false;
        wifiAsamaBaslangic = simdi;
        wifiDenemeNo++;
        denenenAg = "?";
        WiFi.disconnect();                          // yarım kalmış bağlanmayı durdur, yoksa tarama başlamaz
        wifiAsama = WIFI_KESILIYOR;                 // taramayı hemen başlatma, kesme bitmeden tarama düşüyor
      }
      break;
    }

    case WIFI_KESILIYOR:
      if (simdi - wifiAsamaBaslangic >= WIFI_KESME_BEKLEME_MS) {
        wifiAsamaBaslangic = simdi;
        if (WiFi.scanNetworks(true) == WIFI_SCAN_FAILED) {   // arka planda tarama
          wifiDenemeBitti("tarama baslatilamadi");
          hizliTekrar = true;
          sonWifiDeneme = simdi ? simdi : 1;
        } else {
          wifiAsama = WIFI_TARAMA;
        }
      }
      break;

    case WIFI_TARAMA: {
      int16_t n = WiFi.scanComplete();
      if (n == WIFI_SCAN_RUNNING) {
        if (simdi - wifiAsamaBaslangic > 10000UL) { WiFi.scanDelete(); wifiDenemeBitti("tarama zaman asimi"); }
        break;
      }
      if (n < 0) {
        char m[48];
        snprintf(m, sizeof(m), "tarama basarisiz, %d sn sonra tekrar", WIFI_TARAMA_TEKRAR_SN);
        wifiDenemeBitti(m);
        hizliTekrar = true;
        sonWifiDeneme = simdi ? simdi : 1;
        break;
      }
      int enIyi = -1;
      int32_t enIyiRssi = INT32_MIN;
      for (int i = 0; i < n; i++) {
        String ad = WiFi.SSID(i);
        for (int a = 0; a < AG_SAYISI; a++)
          if (ad == AGLAR[a].ad && WiFi.RSSI(i) > enIyiRssi) { enIyi = a; enIyiRssi = WiFi.RSSI(i); }
      }
      WiFi.scanDelete();
      if (enIyi < 0) {
        char m[48];
        snprintf(m, sizeof(m), "kayitli ag gorunmuyor (%d ag tarandi)", n);
        wifiDenemeBitti(m);
        break;
      }
      denenenIndeks = enIyi;
      denenenAg = AGLAR[enIyi].ad;
      Serial.printf("WiFi deneme #%u: '%s' rssi=%d, baglaniyor\n", wifiDenemeNo, denenenAg, enIyiRssi);
      sonKopmaSebebi = 0;                               // bundan sonra gelen kopma bu denemeye ait
      girisTekrarYapildi = false;
      girisTekrarZamani = 0;
      WiFi.begin(AGLAR[enIyi].ad, AGLAR[enIyi].sifre);  // BSSID ve kanal sabitlenmez
      wifiAsamaBaslangic = simdi;
      wifiAsama = WIFI_BAGLANIYOR;
      break;
    }

    // WiFi.status() önceki denemeden kalan WL_NO_SSID_AVAIL'i sıfırlamadığı için
    // başarısızlık begin'den sonra gelen kopma olayıyla anlaşılır.
    // Sebep 8 (kart kendisi bıraktı) hiçbir zaman etkin noktanın reddi değildir, begin'in kendi
    // kesmesinden ya da çekirdeğin ilk-bağlanma tekrarından gelir; sayılmaz, zaman aşımına bırakılır.
    // Etkin nokta girişi reddederse (2, 15, 204; eski bağlantıyı hâlâ açık sandığında olur)
    // aynı denemede 1 sn sonra, yeniden taramadan bir kez daha begin.
    case WIFI_BAGLANIYOR: {
      uint8_t s = sonKopmaSebebi;
      if (girisTekrarZamani) {
        if ((long)(simdi - girisTekrarZamani) >= 0) {
          girisTekrarZamani = 0;
          if (WiFi.status() != WL_IDLE_STATUS) {       // IDLE: çekirdeğin kendi tekrarı ilişkilendi, IP bekleniyor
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
               const String &ekBaslik2 = "", const String &ekDeger2 = "", String *cevap = nullptr) {
  esp_task_wdt_reset();          // en kötü durumda DNS + bağlanma 5 + TLS 10 + cevap 10 sn, ~50 sn < WDT_SN
  WiFiClientSecure istemci;
  istemci.setInsecure();
  istemci.setHandshakeTimeout(10);  // varsayılan 120 sn, watchdog'u aşardı
  HTTPClient http;
  http.setConnectTimeout(5000);
  http.setTimeout(10000);
  if (!http.begin(istemci, url)) return -1;
  if (icerikTuru) http.addHeader("Content-Type", icerikTuru);
  if (ekBaslik1.length()) http.addHeader(ekBaslik1, ekDeger1);
  if (ekBaslik2.length()) http.addHeader(ekBaslik2, ekDeger2);
  int kod = http.sendRequest(yontem.c_str(), govde);
  if (kod < 200 || kod >= 300) Serial.printf("HTTP %d: %s\n", kod, http.getString().c_str());
  else if (cevap) *cevap = http.getString();   // 2xx gövdesi sadece isteyene okunur
  http.end();
  esp_task_wdt_reset();
  return kod;
}

// Alan sırası: 1 toprak, 2 hava sıcaklığı, 3 hava nemi, 4 ışık, 5 ve 6 boş (eskiden MLX), 7 VPD, 8 durum.
// HTTP kodunu döndürür; < 0 bağlantı/zaman aşımı hatası, 0 kayıt düşmedi (anahtar yok ya da ThingSpeak reddetti).
// ThingSpeak kaydı almazsa (15 sn sınırı) HTTP 200 ile gövdede "0" döner; bu başarısız sayılır ama
// ağ çalıştığı için gonderimSonucu()'ndaki hata sayacını artırmaz.
int thingspeakGonder(const Olcum &o) {
  if (strlen(THINGSPEAK_YAZMA_ANAHTARI) == 0) { Serial.println("ThingSpeak: anahtar yok, atlandi"); return 0; }
  String g = "api_key=" + String(THINGSPEAK_YAZMA_ANAHTARI);
  if (!isnan(o.toprakYuzde)) g += "&field1=" + sayi(o.toprakYuzde, 1);
  if (!isnan(o.havaSicaklik)) g += "&field2=" + sayi(o.havaSicaklik);
  if (!isnan(o.havaNem)) g += "&field3=" + sayi(o.havaNem, 1);
  if (!isnan(o.isikYuzde)) g += "&field4=" + sayi(o.isikYuzde, 1);
  if (!isnan(o.vpdKpa)) g += "&field7=" + sayi(o.vpdKpa, 3);
  g += "&field8=" + String((int)o.durum);
  String cevap;
  int kod = httpsIstek("POST", "https://api.thingspeak.com/update", g, "application/x-www-form-urlencoded",
                       "", "", "", "", &cevap);
  cevap.trim();
  if (kod >= 200 && kod < 300 && cevap == "0") {
    Serial.println("ThingSpeak: reddedildi (cevap 0, 15 sn siniri?)");
    kod = 0;
  }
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

// WiFi bağlıyken ThingSpeak'e ulaşılamadıysa (kod < 0) başarısız sayılır; 4xx/5xx sayılmaz, ağ çalışıyordur.
// WiFi hiç yoksa sayılmaz, onu wifiBakim() (WIFI_RESTART_DK) halleder.
// LIMIT'e ulaşınca WiFi kesilir, wifiBakim() bloklamadan yeniden bağlar. Bir sonraki gönderim de
// başarısızsa kart yeniden başlar (açılıştan YENIDEN_BASLAMA_MIN_DK sonra).
void gonderimSonucu(bool gitti) {
  if (gitti) {
    if (ardisikHata) Serial.println("Gonderim duzeldi.");
    ardisikHata = 0;
    return;
  }
  ardisikHata++;
  if (ardisikHata < GONDERIM_HATA_LIMITI) return;

  if (ardisikHata > GONDERIM_HATA_LIMITI && millis() >= YENIDEN_BASLAMA_MIN_DK * 60000UL) {
    Serial.printf("Gonderim %d kez basarisiz, WiFi yeniden baslatma ise yaramadi -> ESP.restart\n", ardisikHata);
    delay(200);
    ESP.restart();
  }
  Serial.printf("Gonderim %d kez basarisiz (WiFi bagli, internet yok?) -> WiFi yeniden baslatiliyor\n", ardisikHata);
  if (ardisikHata > GONDERIM_HATA_LIMITI)
    Serial.printf("Kart %d dk once acildi, ESP.restart ertelendi.\n", YENIDEN_BASLAMA_MIN_DK);
  WiFi.disconnect();
  sonCanliTut = millis();   // kesilen bağlantıya UDP göndermeye çalışmasın
}

void bulutaGonder(Olcum o) {
  if (!wifiBagli()) {
    durumSatiri(0);
    bekleyenGonderim = true;
    return;
  }
  bekleyenGonderim = false;
  o.rssi = WiFi.RSSI();
  int tsKod = HEDEF_THINGSPEAK ? thingspeakGonder(o) : 0;
  if (HEDEF_SUPABASE) supabaseGonder(o);
  if (HEDEF_BLYNK) blynkGonder(o);
  durumSatiri(tsKod);
  gonderimSonucu(tsKod >= 0);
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
    if (HEDEF_BLYNK && wifiBagli()) blynkOlay("sulandi");
    sonBulut = 0;  // grafikte sıçrama hemen görünsün diye hemen gönder
#endif
  } else if (son.durum != oncekiDurum && !ilkTur) {
    if (son.durum == YAKINDA_SULA) sesYakindaSula();
    if (son.durum == SULA) { sesSula(); sonHatirlatma = millis(); }
#if !TEST_MODU
    if (HEDEF_BLYNK && son.durum != NORMAL && wifiBagli())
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

  // Donanım watchdog'u: loop WDT_SN boyunca beslenmezse kart yeniden başlar.
  esp_task_wdt_init(WDT_SN, true);
  esp_task_wdt_add(NULL);

  // RTC belleği: fiş çekildiyse (POWERON) ya da imza tutmuyorsa sıfırla, değilse eğim tamponu korunur.
  bool rtcGecerli = sebep != ESP_RST_POWERON && rtcImza == RTC_IMZA && tamponSayi >= 0 &&
                    tamponSayi <= EGIM_PENCERE_OLCUM && tamponIndeks >= 0 && tamponIndeks < EGIM_PENCERE_OLCUM;
  if (!rtcGecerli) {
    rtcImza = RTC_IMZA;
    wifiRestartSayisi = 0;
    tamponSayi = 0;
    tamponIndeks = 0;
  } else {
    sonEgim = nemEgimiHesapla();
    Serial.printf("RTC: egim tamponu korundu (%d olcum, egim=%.2f %%/sa), art arda WiFi restarti=%u\n",
                  tamponSayi, sonEgim, wifiRestartSayisi);
  }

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
#if YEREL_SAYFA
  sunucu.on("/", yerelSayfa);
  sunucu.on("/veri", yerelVeri);
  sunucu.begin();
#endif
  // Bağlanma loop'ta wifiBakim() ile, bloklamadan.
#endif
}

void loop() {
  esp_task_wdt_reset();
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
  wifiBakim();
  // Kaçan gönderim: bağlantı gelince son ölçümü hemen gönder. Eğim tamponuna tekrar eklenmez.
  // Bir sonraki düzenli gönderime 15 sn'den az kaldıysa (ThingSpeak sınırı) onu bekle.
  if (bekleyenGonderim && wifiBagli()) {
    bekleyenGonderim = false;
    if (BULUT_ARALIGI_SN * 1000UL - (millis() - sonBulut) > 15000UL) {
      Serial.println("Baglanti geldi, kacan gonderim yapiliyor.");
      bulutaGonder(son);
    }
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
