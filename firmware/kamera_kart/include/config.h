#pragma once
// Kamera kartı ayarları. Değerler sadece burada durur.

// ---------- Pinler ----------
#define FLAS_PIN 4   // ESP32-CAM dahili flaş LED'i

// ---------- Ağ dayanıklılığı (5 Aralık: kart T420 etkin noktasına 7/24 bağlı kalacak) ----------
#define WIFI_CANLI_TUT_SN      45  // ağ geçidine küçük UDP paketi; kopuksa yeniden bağlanma denemesi
#define WIFI_KOPUK_LIMIT        4  // art arda bu kadar kontrolde (≈3 dk) bağlantı yoksa WiFi sıfırlanır
#define YENIDEN_BASLAMA_MIN_DK 60  // açılıştan bu süre dolmadan ESP.restart yapılmaz
