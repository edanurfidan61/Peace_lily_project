#pragma once
// Kamera kartı ayarları. Değerler sadece burada durur.

// ---------- Çalışma modu ----------
// DEMO_MODU 1: sunum günü; Supabase fotograflar satırına demo=true yazılır (grafik, model ve etiketlemeye girmez).
#define DEMO_MODU 0

// ---------- Supabase yükleme ----------
#define YUKLEME_PARCA_BAYT   4096    // depoya gönderim parça boyu; her parçada watchdog beslenir
#define YUKLEME_EN_UZUN_SN     60    // bir karenin yüklemesi bundan uzun sürerse bırakılır (SD kaydı durur)

// ---------- Pinler ----------
#define FLAS_PIN 4   // ESP32-CAM dahili flaş LED'i (SD 1-bit modda olduğu için boş)

// ---------- Saat ----------
#define SAAT_DILIMI "<+03>-3"   // İstanbul
#define NTP_SUNUCU1 "pool.ntp.org"
#define NTP_SUNUCU2 "time.google.com"

// ---------- Çekim ----------
// Gündüz/gece: Supabase olcumler'in son satırındaki isik_yuzde (7 Aralık, Edanur).
// isik_yuzde < ISIK_GECE_ESIK gece, > ISIK_GECE_ESIK + ISIK_HISTEREZIS gündüz, arada önceki mod.
// Okunamazsa ya da son satır ISIK_EN_ESKI_DK'dan eskiyse saate göre: GUNDUZ_BASLA_DK – GUNDUZ_BITIS_DK gündüz.
#define ISIK_GECE_ESIK    15    // %
#define ISIK_HISTEREZIS    5    // %
#define ISIK_EN_ESKI_DK   15
#define GUNDUZ_BASLA_DK  (9 * 60)         // 09:00 (Tolga, 13 Aralık)
#define GUNDUZ_BITIS_DK  (16 * 60)        // 16:00 (Tolga, 13 Aralık)
#define GUNDUZ_CEKIM_DK   10
#define GECE_CEKIM_DK     10
#define GUNDUZ_AE_SEVIYE   0    // otomatik pozlama seviyesi, -2..2

// ---------- Gece (7 Aralık: 5-7 Aralık gece kareleri kullanılamaz çıktı, Edanur'un değerleri) ----------
// Elle pozlama: otomatik pozlama ve kazanç kapalı, beyaz dengesi sabit ön ayar. /test_gece ile denenir.
#define FLAS_GUCU_YUZDE   100   // GPIO4 PWM
#define FLAS_ON_SURE_MS   300   // çekimden önce flaş yanık bekleme
#define FLAS_MAKS_SURE_MS 2000  // flaş en fazla bu kadar yanık kalır
#define GECE_ATILAN_KARE    3   // flaş yandıktan sonra okunup atılan kare (pozlama otursun)
#define GECE_POZLAMA     1200   // aec_value, 0..1200
#define GECE_KAZANC        30   // agc_gain, 0..30
#define GECE_WB_MODU        1   // sabit beyaz dengesi: 1 güneşli (flaş LED soğuk beyaz); 2 bulutlu, 3 ofis, 4 ev

// ---------- Ağ dayanıklılığı (5 Aralık: kart T420 etkin noktasına 7/24 bağlı kalacak) ----------
// 7 Aralık: sensör kartıyla aynı bloklamayan yeniden bağlanma (sensor/supabase-blynk).
#define WIFI_CANLI_TUT_SN         45   // bağlıyken ağ geçidine küçük UDP paketi
#define WIFI_DENEME_ARALIK_SN     20   // bağlantı yokken bu kadar saniyede bir: disconnect, tarama, en güçlü kayıtlı ağ
#define WIFI_BAGLANMA_BEKLEME_SN  15   // bir bağlanma denemesinin sonucu en fazla bu kadar beklenir (döngü durmaz)
#define WIFI_KESME_BEKLEME_MS    500   // disconnect'ten sonra taramaya başlamadan önce
#define WIFI_TARAMA_TEKRAR_SN      2   // tarama başarısız olursa bir sonraki deneme bu kadar saniye sonra
#define WIFI_RESTART_DK            5   // bu kadar dakika bağlantı yoksa ESP.restart
#define WIFI_RESTART_ARA_DK       30   // ikinci ve sonraki WiFi restartları: açılıştan en az bu kadar dakika sonra
#define WDT_SN                    30   // donanım watchdog'u: loop bu kadar saniye takılırsa kart yeniden başlar
