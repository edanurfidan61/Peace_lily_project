#pragma once
// Kamera kartı ayarları. Değerler sadece burada durur.

// ---------- Pinler ----------
#define FLAS_PIN 4   // ESP32-CAM dahili flaş LED'i (SD 1-bit modda olduğu için boş)

// ---------- Saat ----------
#define SAAT_DILIMI "<+03>-3"   // İstanbul
#define NTP_SUNUCU1 "pool.ntp.org"
#define NTP_SUNUCU2 "time.google.com"

// ---------- Çekim (5 Aralık: mod şimdilik saate göre, Supabase isik_yuzde E2'de) ----------
#define GUNDUZ_BASLA_SAAT  8    // GUNDUZ_BASLA_SAAT:00 – GUNDUZ_BITIS_SAAT:00 arası gündüz
#define GUNDUZ_BITIS_SAAT 19
#define GUNDUZ_CEKIM_DK   10
#define GECE_CEKIM_DK     30
#define GUNDUZ_AE_SEVIYE   0    // otomatik pozlama seviyesi, -2..2

// ---------- Gece (TAHMİNİ, 6 Aralık'ta SD fotoğraflarına göre ayarlanacak) ----------
#define FLAS_GUCU_YUZDE   15    // GPIO4 PWM; plandaki başlangıç değeri
#define FLAS_ON_SURE_MS  300    // çekimden önce flaş yanık bekleme
#define GECE_POZLAMA     300    // aec_value 0..1200
#define GECE_KAZANC        5    // agc_gain 0..30
#define GECE_WB_MODU       1    // 1 güneşli (flaş LED soğuk beyaz); 0 oto, 2 bulutlu, 3 ofis, 4 ev

// ---------- Ağ dayanıklılığı (5 Aralık: kart T420 etkin noktasına 7/24 bağlı kalacak) ----------
#define WIFI_CANLI_TUT_SN      45  // ağ geçidine küçük UDP paketi; kopuksa yeniden bağlanma denemesi
#define WIFI_KOPUK_LIMIT        4  // art arda bu kadar kontrolde (≈3 dk) bağlantı yoksa WiFi sıfırlanır
#define YENIDEN_BASLAMA_MIN_DK 60  // açılıştan bu süre dolmadan ESP.restart yapılmaz
