# Barış Çiçeği IoT

Bir barış çiçeğinin susuzluğunu izleyen ve sulama zamanını önceden söyleyen IoT düzeneği. Kocaeli Üniversitesi, Gömülü Sistem Tasarımı dersi projesi (2026–27 Güz).

**Ekip:** Edanur Fidan (donanım, firmware, kalibrasyon) · Tolga Boz (veritabanı, web, makine öğrenmesi)

## Ne yapıyor

- **Erken uyarı:** Toprak kurumaya başlayınca YAKINDA SULA, kuruyunca SULA der.
- **Solma tahmini:** Lineer regresyonla bitkinin kaç saat sonra sarkacağını tahmin eder.
- **Doğru karar:** Yaprak sarkmış ama toprak ıslaksa sulama gerekmediğini (SULAMA) karar ağacıyla ayırt eder.

Durum LCD, RGB LED ve buzzer ile yerelde gösterilir; internet olmadan da çalışır. Veri buluta gönderilir ve web sayfasında canlı izlenir.

## Donanım

| Kart | Parçalar |
|---|---|
| Sensör kartı (ESP32) | Toprak nemi (HW-103), DHT22, LDR, MLX90614 (yaprak sıcaklığı), I2C LCD, RGB LED, buzzer |
| Kamera kartı (ESP32-CAM) | OV2640 kamera, flaş LED, SD kart; gündüz 5 dk, gece 30 dk'da bir (flaşlı) fotoğraf |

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
5. **Web (yerelde):**
   ```bash
   python -m http.server -d web 8000
   ```

## Geliştirme

Her iş ayrı bir dalda yapılır, pull request açılır, diğer kişi inceleyip birleştirir. Commit mesajı `alan: ne yapıldı` biçiminde. Çalışma kuralları `CLAUDE.md`'de, PR sırası `IMPLEMENTATION_PLAN.md`'de.