#pragma once

// ---------- Çalışma modu ----------
// TEST_MODU 1: ağ yok, 2 saniyede bir seri ekrana yazar (sensörleri tek tek denerken kullan)
#define TEST_MODU 0
// DEMO_MODU 1: sunum günü. 3 sn'de bir yerel ölçüm, 20 sn'de bir buluta gönderim,
// buzzer sessiz saat tanımaz, SULA hatırlatması her dakika.
#define DEMO_MODU 0

// ---------- Pinler (değiştirmeden önce Edanur'a sor) ----------
#define PIN_DHT          4   // DHT22 DATA
#define PIN_LDR         34   // LDR modülü AO (ADC1)
#define PIN_TOPRAK_AO   35   // HW-103 AO (ADC1)
#define PIN_TOPRAK_VCC  26   // HW-103 VCC, sadece ölçümde HIGH
#define PIN_SDA         21   // I2C: sadece LCD (0x27 ya da 0x3F)
#define PIN_SCL         22
#define PIN_BUZZER      25
#define PIN_LED_R       27
#define PIN_LED_G       32
#define PIN_LED_B       33

// ---------- Gösterge donanımı ----------
// LCD 1 Aralık'ta takılı değil: VIN'den beslenmedi, arka ışık yanmadı. Adres ölçülmedi.
// Takılınca LCD_VAR 1 yap; açılışta seri ekrandaki I2C taramasında 0x3F görürsen adresi değiştir.
#define LCD_ADRES       0x27
#define LCD_VAR         0
#define RGB_ORTAK_ANOT  1      // 1 Aralık: ortak anot, uzun bacak 3V3'te (pin LOW = renk yanar)
#define BUZZER_PASIF    0      // 1 Aralık: aktif buzzer, düz HIGH ile ötüyor
#define BUZZER_VAR      1
#define SESSIZ_BAS_SAAT 22     // 22:00 - 09:00 arası buzzer susar (DEMO_MODU'nda susmaz)
#define SESSIZ_BIT_SAAT  9

// ---------- Zamanlama ----------
#if DEMO_MODU
#define YEREL_ARALIK_SN        3     // ekran, LED, sulama algılama
#define BULUT_ARALIGI_SN      20     // ThingSpeak en az 15 sn ister
#define SULA_HATIRLATMA_DK     1
#else
#define YEREL_ARALIK_SN       60
#define BULUT_ARALIGI_SN     300     // 5 dakika
#define SULA_HATIRLATMA_DK    30
#endif
#define TOPRAK_ISINMA_MS     200   // sensöre güç verdikten sonra bekleme
#define TOPRAK_ORNEK_SAYISI   10   // ortalaması alınan okuma sayısı

// ---------- Kalibrasyon (1 Aralık 2026'da ölçüldü, bkz. data/kalibrasyon.md) ----------
// Çatal havada (kuru) ve bir bardak suda (ıslak) iken TEST_MODU'nda okunan ham değerler.
// KURU = ADC tavanı (4095); havadaki gerçek değer bunun üstünde, kırpılmış.
#define TOPRAK_HAM_KURU   4095
#define TOPRAK_HAM_ISLAK  1286
// LDR: ışık arttıkça ham değer düşüyor (1 Aralık 2026: elle kapalı 4095, oda ~320; bkz. data/kalibrasyon.md).
#define LDR_TERS 1

// ---------- Kural tabanlı durum makinesi eşikleri (Döngü 1'den sonra güncelle) ----------
#define ESIK_SULA_YUZDE          25.0   // bunun altı: SULA
#define ESIK_YAKINDA_YUZDE       40.0   // bunun altı: YAKINDA_SULA
#define ESIK_YAKINDA_SAAT        24.0   // eğime göre SULA eşiğine bu kadar saatten az kaldıysa: YAKINDA_SULA
#define SULAMA_ALGILAMA_ARTIS    15.0   // nem iki yerel ölçüm arasında bu kadar artarsa "sulandı"
#define EGIM_PENCERE_SAAT         6.0   // eğim son 6 saatten hesaplanır
#define EGIM_PENCERE_OLCUM (int)(EGIM_PENCERE_SAAT * 3600 / BULUT_ARALIGI_SN)

// ---------- Veri hedefleri (1: açık, 0: kapalı) ----------
#define HEDEF_THINGSPEAK 1   // 0 olursa WiFi kurtarma çalışmaz (hata sayacı ThingSpeak sonucuna bakar)
#define HEDEF_SUPABASE   1
#define HEDEF_BLYNK      1
#define BLYNK_SUNUCU     "sgp1.blynk.cloud"   // Blynk hesabının bölge sunucusu

// ---------- Ağ dayanıklılığı (5 Aralık: etkin nokta kartı birkaç saat sonra düşürüyordu) ----------
#define WIFI_CANLI_TUT_SN       45   // bağlıyken ağ geçidine küçük UDP paketi
// 7 Aralık: etkin nokta kapanıp açılınca kart 5 dk bağlanmadı; yeniden bağlanma bloklamadan, kendi kodumuzla.
#define WIFI_DENEME_ARALIK_SN     20   // bağlantı yokken bu kadar saniyede bir: disconnect, tarama, en güçlü kayıtlı ağ
#define WIFI_BAGLANMA_BEKLEME_SN  15   // bir bağlanma denemesinin sonucu en fazla bu kadar beklenir (döngü durmaz)
#define WIFI_KESME_BEKLEME_MS    500   // disconnect'ten sonra taramaya başlamadan önce (hemen taranınca tarama düşüyordu)
#define WIFI_TARAMA_TEKRAR_SN      2   // tarama başarısız olursa bir sonraki deneme bu kadar saniye sonra
#define WIFI_RESTART_DK            5   // bu kadar dakika bağlantı yoksa ESP.restart
#define WIFI_RESTART_ARA_DK       30   // ikinci ve sonraki WiFi restartları: açılıştan en az bu kadar dakika sonra
#define WDT_SN                    60   // donanım watchdog'u: loop bu kadar saniye takılırsa kart yeniden başlar
// WiFi bağlı ama ThingSpeak'e ulaşılamıyorsa (internet yok):
#define GONDERIM_HATA_LIMITI     3   // art arda bu kadar başarısız gönderimde WiFi yeniden başlar
#define YENIDEN_BASLAMA_MIN_DK  60   // o da olmazsa ESP.restart, ama kart açıldıktan bu kadar dakika sonra

// ---------- Yerel sayfa ----------
// 1: aynı ağdaki telefon/bilgisayar kartın IP'sinden (ya da http://YEREL_AD.local) son ölçümü görür.
#define YEREL_SAYFA 1
#define YEREL_AD    "baris-cicegi"

// ---------- Saat ----------
#define NTP_SUNUCU  "pool.ntp.org"
#define SAAT_DILIMI "<+03>-3"   // İstanbul, UTC+3
