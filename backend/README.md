# Backend

Bulutta iki kayıt yeri var: Supabase (ölçümler, fotoğraflar, gözlemler) ve ThingSpeak (ölçümler). Blynk sadece telefondan canlı izleme içindir, veri indirmede kullanılmaz.

## Supabase

Projeyi ve Blynk'i Edanur kurdu; Tolga'nın da erişimi var. Şemanın kaydı [`schema.sql`](schema.sql)'dedir: tablolar, kısıtlar, RLS politikaları ve Storage kuralları. Panelde şema değişirse bu dosya da aynı PR'da güncellenir.

| Tablo | Kim yazar | Ne |
|---|---|---|
| `olcumler` | sensör kartı, 5 dakikada bir | toprak, hava sıcaklığı ve nemi, ışık, VPD, nem eğimi, `durum`, `demo` |
| `fotograflar` | kamera kartı, her kare yüklendikten sonra | `dosya_yolu`, `boyut_bayt`, `aydinlatma` (`gunduz` / `gece`), `demo`; `etiket` ve `dongu` boş |
| `gozlemler` | kimse (boş) | Gözlemler `data/gozlem_gunlugu.csv`'de tutulur |

İki tabloda da `zaman` sunucunun satırı eklediği andır; kartlar zaman göndermez. Fotoğrafın çekim anı `dosya_yolu`'ndaki addadır.

Fotoğraflar Storage'daki `fotograflar` deposuna `YYYY-AA-GG/<SD'deki dosya adı>` yoluyla yüklenir (herkese açık depo, en çok 2 MB, sadece JPEG). Yüklenemeyen kare SD'de kalır, tekrar yüklenmez.

**Erişim:** Üç tabloda RLS açık. anon her tabloda sadece okur (select) ve ekler (insert); update ve delete politikası ve yetkisi yok. Storage'da anon `fotograflar` deposunu okur ve depoya yükler; update ve delete politikası olmadığı için üzerine yazamaz ve silemez. Ayrıntı `schema.sql`'de.

**Anahtarlar:** Kartlar, web ve bilgisayardaki betikler publishable (anon) anahtarı kullanır; sadece `apikey` başlığıyla gönderilir (JWT değildir, `Authorization: Bearer` ile gönderilmez). Betikler için URL ve anahtar `.env`'de durur (`.env.example`).

**Zaman:** Sütunlar `timestamptz`. Panel saatleri UTC gösterir (18:26 = 21:26 +03); `tools/veri_indir.py` CSV'ye +03 yazar.

## ThingSpeak

Kanal 3607099 ("Baris Cicegi Izleme"), okuması herkese açık, anahtar gerekmez. Sensör kartı 5 dakikada bir yazar; yazma anahtarı kartın `secrets.h`'sindedir.

| Alan | Değer |
|---|---|
| field1 | `toprak_yuzde` |
| field2 | `hava_sicaklik` (°C) |
| field3 | `hava_nem` (%) |
| field4 | `isik_yuzde` |
| field5 | `yaprak_sicaklik`, boş (MLX90614 arızalı, 1 Aralık) |
| field6 | `delta_t`, boş |
| field7 | `vpd_kpa` |
| field8 | `durum` (0 NORMAL, 1 YAKINDA_SULA, 2 SULA) |

Alan sırası değişmez; 5 ve 6 boş kalır. `nem_egimi` ThingSpeak'e gönderilmez.

## Veriyi indirme

```bash
pip install -r tools/requirements.txt
python tools/veri_indir.py        # data/raw/: olcumler, fotograflar, gozlemler, thingspeak, sd_kareler (.csv)
python tools/veri_envanteri.py    # data/raw/envanter.csv (saat saat), bosluklar.csv, ekrana özet
```

SD kartın kopyası (Drive) elle `data/raw/sd/`'ye konur; `veri_indir.py` oradaki kareleri listeler, Supabase'e yüklemez. `data/raw/` git'e girmez.
