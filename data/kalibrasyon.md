# Kalibrasyon kayıtları

Değerleri `firmware/sensor_kart/include/config.h`'ye de yaz.

## Toprak nemi (HW-080 + HW-103), TEST_MODU'nda ham değer
| Tarih | Durum | Ham değer (ortalama) | Not |
|---|---|---|---|
| 2026-12-01 | Çatal havada (kuru) | 4095 | → TOPRAK_HAM_KURU. ADC tavanı (12 bit), gerçek kuru değer kırpılmış |
| 2026-12-01 | Çatal bardak suda (sadece metal kısım) | 1286 | → TOPRAK_HAM_ISLAK |
| 2026-12-01 | Saksıda, sulamadan önce | 3890 | Kalıcı yerinde; yeni değerlerle ~%7 |
| | Saksıda, bol sulamadan 1 saat sonra | | Döngü başlangıcı |

Ölçüm yöntemi (toprak):

- `firmware/sensor_kart/kalibrasyon_olc.py` ile, kart `TEST_MODU 1`'de. Her adımda 20 okuma; her okuma firmware'de 10 örneğin ortalaması. Ham okumalar: `data/kalibrasyon/toprak_ham.csv`.
- Sensör GPIO26'dan beslenir, okumadan 200 ms önce açılır (`TOPRAK_ISINMA_MS`).
- Her adımdan önce değer izlendi; okuma başına değişim ~3 birimin altına inince ölçüldü.
- Kuru: 20 okumanın hepsi 4095, std 0.
- Islak: musluk suyu dolu kavanoz. Çatal elde tutulurken ve metal tam batmamışken değer 1136–1581 arasında kaydı. Çatal kavanoza bantlanıp metal kısım tamamen batırılınca 1282–1291'de oturdu. n=20, std 4,3.
- Saksı (sulamadan önce): çatal Döngü 1'deki kalıcı yerinde. n=20, std 10,6.
- LDR, DHT22 ve MLX90614 bu ölçümde bağlı değildi; CSV'deki `isik_ham` anlamsız.

## LDR
| Durum | Ham değer |
|---|---|
| Oda karanlık | |
| Gündüz, perde açık | |
| Masa lambası açık | |

## MLX90614
| Durum | Yaprak °C | Hava °C (DHT22) | ΔT |
|---|---|---|---|
| Bitki iyi sulanmış, gündüz | | | |
