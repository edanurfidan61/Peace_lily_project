# Barış Çiçeği IoT

Bir barış çiçeğinin susuzluğunu izleyen ve sulama zamanını önceden söyleyen IoT düzeneği. Kocaeli Üniversitesi, Gömülü Sistem Tasarımı dersi projesi (2026–27 Güz).

**Ekip:** Edanur Fidan (donanım, firmware, kalibrasyon) · Tolga Boz (veritabanı, web, makine öğrenmesi)

## Ne yapıyor

- **Erken uyarı:** Toprağın SULA eşiğine inmesine 24 saatten az kalınca YAKINDA SULA, eşiğin altına inince SULA der.
- **Kalan saat:** Son 48 saatlik toprak eğiminden toprağın SULA eşiğine kaç saat sonra ineceğini hesaplar. Lineer regresyon toprak nemini ileriye tahmin eder.
- **Karar ağacı:** SULA / NORMAL kararını ve SULA eşiğini sensör verisinden öğrenir. Bilgisayarda eğitilir, karta C kodu olarak yüklenir.

Yaprak sarkmış ama toprak ıslak durumu (SULAMA) modelde yoktur; 5 Aralık'taki sulamadan sonra bir kez görüldü ve tek olay olarak anlatılır.

Durum LCD, RGB LED ve buzzer ile yerelde gösterilir; internet olmadan da çalışır. Veri buluta gönderilir ve web sayfasında canlı izlenir.

## Donanım

| Kart | Parçalar |
|---|---|
| Sensör kartı (ESP32) | Toprak nemi (HW-103), DHT22, LDR, I2C LCD, RGB LED, buzzer |
| Kamera kartı (ESP32-CAM) | OV2640 kamera, flaş LED, SD kart; gündüz ve gece 10 dk'da bir fotoğraf (gece flaşlı) |

Pin bağlantıları `CLAUDE.md` > Donanım bölümünde.

## Veri akışı

```
Sensör kartı ──► ThingSpeak (8 alan)
      │
      ├──────► Supabase: olcumler ◄── Kamera kartı (gündüz/gece modu için okur)
      │                                    │
      └──────► Blynk (bildirim)            └──► Supabase Storage + fotograflar

Supabase ──► web/ (canlı izleme, gözlem formu)
         └─► tools/veri_indir.py ──► data/raw/ ──► ml/ (özellikler, regresyon, karar ağacı, Edge Impulse)
```

## Klasörler

| Klasör | İçerik |
|---|---|
| `firmware/sensor_kart/` | Sensör kartı (PlatformIO) |
| `firmware/kamera_kart/` | Kamera kartı (PlatformIO) |
| `backend/` | Supabase şeması (`schema.sql`), kurulum adımları |
| `web/` | Tek sayfalık statik site (supabase-js, Chart.js) |
| `tools/` | Veri indirme betikleri |
| `ml/` | Görüntü özellikleri, veri hazırlama, regresyon, karar ağacı |
| `data/` | Kalibrasyon notları, gözlem günlüğü (`raw/` git'e girmez) |
| `docs/` | Devre şeması, fotoğraflar, rapor ve sunum |

## Kurulum

1. **Anahtarlar:** `.env.example`'ı `.env` olarak kopyala; her firmware klasöründe `secrets.h`'yi oluştur. Değerleri ekipten birebir mesajla al. Bu dosyalar commit'lenmez.
2. **Veritabanı:** `backend/README.md`'deki adımlar (Supabase projesi, `schema.sql`, ThingSpeak kanalı).
3. **Firmware:**
   ```bash
   pio run -d firmware/sensor_kart -t upload
   pio device monitor -b 115200
   ```
4. **Veri ve ML:**
   ```bash
   pip install -r tools/requirements.txt
   python tools/veri_indir.py
   ```
5. **Web (yerel ağda, telefondan):** `web/ayar.example.js`'i `web/ayar.js` adıyla kopyala, Supabase URL'sini ve publishable anahtarı yaz (`web/ayar.js` git'e girmez). Sonra **sadece `web/` klasörünü** servis et:
   ```bash
   python -m http.server -d web 8000 --bind 0.0.0.0
   ```
   Telefon aynı WiFi'de `http://<bilgisayarın-yerel-ip>:8000` adresini açar (IP: `ipconfig` > IPv4). Windows güvenlik duvarı sorarsa sadece özel ağa izin ver. Sayfa `?demo=1` ile sadece demo ölçümlerini gösterir.

   **Repo kökünü asla servis etme** (`-d web` olmadan çalıştırma): `.env` ve kartların `secrets.h` dosyaları ağdaki herkese açılır.

## Geliştirme

Her iş ayrı bir dalda yapılır ve pull request açılır. Diğer kişi inceleyip onaylar, PR'ı açan kişi birleştirir. Commit mesajı `alan: ne yapıldı` biçiminde. Çalışma kuralları `CLAUDE.md`'de, PR sırası `IMPLEMENTATION_PLAN.md`'de.