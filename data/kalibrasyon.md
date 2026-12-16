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
| Tarih | Durum | Ham değer (ortalama) | Not |
|---|---|---|---|
| 2026-12-01 | Elle kapalı | 4095 | ADC tavanı, kırpılmış |
| 2026-12-01 | Oda ışığı | 320 | Yağmurlu gündüz, sadece doğal ışık; bulutlar yüzünden 15 dk içinde ~320 ile ~880 arasında değişti |
| | Masa lambası / pencere | | Ölçülmedi: odada masa lambası yok, fırtınalı havada doğal ışık çok değişkendi |

Ölçüm yöntemi (LDR):

- `kalibrasyon_olc.py --sensor ldr` ile, kart `TEST_MODU 1`'de. Her adımda 20 okuma; her okuma firmware'de 10 örneğin ortalaması. Ham okumalar: `data/kalibrasyon/ldr_ham.csv`.
- LDR modülü: VCC 3V3, AO GPIO34, GND. İlk denemede bağlantı gevşekti (sabit 0 okundu); düzeltildikten sonra ölçüldü.
- Elle kapalı: avuçla tamamen örtüldü, 20 okumanın 19'u 4095 (std 0,4). Avuç tam örtmeyince ~2160 okunuyordu.
- Oda ışığı: n=20, std 9,4. Tavan ampulü gündüz açıldığında değeri ~100 birim düşürdü; gece açılmayacağı için ölçülmedi.
- Sonuç: ışık arttıkça ham değer düşüyor → `LDR_TERS 1`.
- Oda çatı katı ve gece kullanılmıyor; gece ışığı karanlık ya da sokak lambası. Kapalı havada oda ışığı ~%92 çıktı; güneşli gündüz değerleri %95-100'de toplanabilir.

## Kamera (ESP32-CAM)

Değerler `firmware/kamera_kart/include/config.h`'dedir.

| Tarih | Mod | Flaş gücü | Pozlama | Kazanç | `ISIK_GECE_ESIK` | Kağıt RGB ortalaması | Referans kare |
|---|---|---|---|---|---|---|---|
| 2026-12-07 | Gündüz | kapalı | otomatik (AE, seviye 0) | otomatik (AGC) | %15 | ölçülmedi, T3 ertelendi | `2026-12-12_13-00.jpg` |
| 2026-12-11 | Gece | %100 | 1200 | 30 | %15 | ölçülmedi, T3 ertelendi | `2026-12-12_03-10_gece.jpg` |

## Gösterge donanımı (2026-12-01)

Geçici bir test programıyla (repoda değil) pinler tek tek sürüldü, sonuç gözle ve kulakla kontrol edildi.

| Parça | Test | Gözlem | → config.h |
|---|---|---|---|
| RGB LED | Sırayla tek pin LOW, diğer ikisi HIGH; sonra üçü HIGH | 27 kırmızı, 32 yeşil, 33 mavi yandı; üçü HIGH iken söndü. Uzun bacak 3V3'te | `RGB_ORTAK_ANOT 1` |
| Buzzer | 1 sn düz HIGH, sonra 1 sn `tone` 2000 Hz | Düz HIGH ile yüksek sesli bip; `tone` ile daha kalın bip | `BUZZER_PASIF 0` (aktif) |
| LCD | I2C tarama | Arka ışık yanmadı; SDA/SCL'de dış pull-up yok, LCD kartı VIN'den beslenmedi. LCD çıkarıldı, adres ölçülmedi | `LCD_VAR 0` |

## MLX90614

Arızalı çıktı, 1 Aralık'ta devreden çıkarıldı (bkz. `IMPLEMENTATION_PLAN.md` > Alınan kararlar). 0x00 ve 0x7F adreslerinde ACK verdi ama okumalar 0x0000 ve PEC'i geçersizdi; güç, kablo, lehim, hız ve USB portu değiştirilerek denendi.
