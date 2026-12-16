# Barış Çiçeği IoT

Gömülü Sistem Tasarımı dersi için iki kişilik proje (Edanur, Tolga). Sunum 21 Aralık 2026 Pazartesi, yüz yüze (14 Aralık'tan kaydı).

Bir barış çiçeğinin susuzluğunu izleyen düzenek. Sensör kartı (ESP32) toprak nemi, hava sıcaklığı/nemi ve ışığı ölçer; durumu LCD, RGB LED ve buzzer ile gösterir, veriyi ThingSpeak, Supabase ve Blynk'e gönderir. Kamera kartı (ESP32-CAM) bitkinin fotoğrafını 7/24 çeker. Python betikleri veriyi indirip görüntü özellikleri, regresyon ve karar ağacı üretir; statik bir web sayfası canlı durumu gösterir.

Üç hedef:
1. Erken uyarı (YAKINDA_SULA): toprağın SULA eşiğine inmesine 24 saatten az kalınca.
2. Kalan saat: son 48 saatlik toprak eğimiyle toprağın SULA eşiğine kaç saat sonra ineceği (pencere T7'de seçildi; en az %75'i dolu veriyle). Lineer regresyon toprak nemini ileriye tahmin eder.
3. Karar: karar ağacı SULA / NORMAL ayırır ve SULA eşiğini verir. Bilgisayarda offline eğitilir, karta C başlık dosyası olarak gider. SULAMA (sarkmış ama toprak ıslak) model çıktısı değildir; 5 Aralık'taki sulamadan sonraki tek olay olarak anlatılır.

Takvim ve görev dağılımı ekibin plan dokümanındadır (v2). Geliştirme sırası `IMPLEMENTATION_PLAN.md`'de.

## Kim, hangi klasör

| Kişi | Klasörler |
|---|---|
| Edanur | `firmware/sensor_kart/`, `firmware/kamera_kart/`, `docs/`, `data/kalibrasyon.md`, `data/gozlem_gunlugu.csv` |
| Tolga | `backend/`, `web/`, `tools/`, `ml/` |
| Ortak | `CLAUDE.md`, `IMPLEMENTATION_PLAN.md`, `README.md`, `.gitignore`, `.env.example` |

- Oturum başında kiminle çalıştığını `git config user.name`'den anla. Belirsizse sor.
- Sadece o kişinin klasörlerini değiştir. Başka klasörde ya da ortak dosyada değişiklik gerekiyorsa önce söyle; kullanıcı diğer kişiye haber verdikten sonra yap.

## Çalışma şekli

- Sıradaki iş `IMPLEMENTATION_PLAN.md`'de, kişinin bölümündeki işaretlenmemiş ilk PR'dır.
- Her PR'da sadece "Yapılacaklar" yapılır. Kapsam dışı bir şey gerekirse sor.
- "Gerekli" satırındaki girdi yoksa kullanıcıdan iste; gelene kadar o PR'ı bekletip sıradakine geçebilirsin.
- Benimle Türkçe konuş. Kod yorumları, commit ve PR metinleri de Türkçe.

### Kararlar ikiye ayrılır

- **Teknik karar:** Ölçülen değeri, eşiği ya da veriyi değiştirmeyen, kolayca geri alınabilen seçimler (kod yapısı, fonksiyon adı, hata mesajı, grafik rengi). Sormadan en makul seçeneği uygula, PR açıklamasının Notlar kısmına bir satır yaz.
- **Ölçüm ya da veri kararı:** Eşik değerleri (`ESIK_*`), kalibrasyon değerleri, pin atamaları, ölçüm/çekim aralıkları, `karar` etiketinin tanımı, veritabanı şeması ve erişim kuralları, model girdileri. Tahmin etme. Sorularını tek mesajda, her birine önerinle ver; cevap gelene kadar o karara bağlı olmayan kısımla devam et.
- Emin değilsen ölçüm kararı say.
- Cevaplanmayan sorular PR'ın Notlar kısmına ve `IMPLEMENTATION_PLAN.md` > Bekleyen kararlar'a yazılır.

## Donanımla doğrulama

Claude kartları, LCD'yi, LED'i ya da bitkiyi göremez. Derlenmesi bitti demek değildir.

- Firmware değişikliğinden sonra kodu derle (`pio run`), sonra dur. Karta yüklemeyi kullanıcı onaylamadan yapma.
- "Bitti sayılır" maddesi fiziksel bir gözlem istiyorsa (LCD'de yazı, LED rengi, fotoğraftaki kağıdın rengi) kullanıcıdan seri ekran çıktısını, Supabase'deki satırı ya da gözlemi iste ve ona göre karar ver.
- Her karta yükleme: önce mevcut commit'e tag (`git tag dongu2-oncesi` gibi), sonra yükleme, sonra kontrol: seri ekranda bir ölçüm, 5 dakika içinde Supabase ve ThingSpeak'te yeni satır, LCD doğru durumda. Kullanıcıya yüklemeyi gözlem günlüğüne `firmware_guncellendi` olarak yazmasını hatırlat.
- **Döngü 2 boyunca (5 Aralık 14:51'den sunuma kadar) kartlara yükleme yapılmaz.** Değişiklikler commit'lenip PR'a girer; karta sunum sabahı demo moduyla birlikte tek seferde yüklenir (`IMPLEMENTATION_PLAN.md` > E5, E6). İstenirse uyar ve dur.

## Git akışı

Commit, push ve PR'ı sen yaparsın. PR'ı diğer kişi inceler ve GitHub'da Approve verir; sonra PR'ı açan kişi GitHub'da "Create a merge commit" ile birleştirir ve dalı siler. Birleştirmeyi ve dal silmeyi kişi GitHub'da kendisi yapar, sen yapmazsın (aşağıdaki yasak listesi senin içindir).

- Üst üste açılmış PR'lar en üsttekinden başlanarak birleştirilir. Bir PR birleşmeden onun dalı silinmez; GitHub dalı silinen açık PR'ı kapatır.

- **İzinli:** `git status`, `git diff`, `git log`, `git branch`, `git fetch`, `git switch`, `git pull --ff-only`, `git add <dosya>`, `git commit`, `git tag`, `git push -u origin <branch>`, `git push origin <tag>`, `gh pr create`, `gh pr view`.
- **Yasak:** `main`'e doğrudan commit ya da push, force push, `reset --hard`, `rebase`, push edilmiş commit'i `--amend`, `--no-verify`, `gh pr merge`, branch silme, `git add -A` / `git add .`.
- **Attribution yok:** Commit mesajlarına ve PR açıklamalarına `Co-Authored-By`, "Generated with Claude Code" ya da benzeri satır ekleme.
- **PR başında:** `git switch main && git pull --ff-only`, sonra plandaki adla `git switch -c <branch>`.
- **Her adımda:** Anlamlı küçük bir adımı bitirince firmware'de `pio run`, Python'da betiği örnek veriyle çalıştır. Hata varsa commit atma, düzelt. Değişen dosyaları tek tek `git add` ile ekle.
- **Kritik değişikliklerde commit'ten önce dur:** Değişen dosyaları, diff özetini ve önerdiğin commit mesajını ver, onay bekle. Kritik sayılanlar:
  - `config.h` içindeki eşik, kalibrasyon, pin ve aralık değerleri
  - `backend/schema.sql` ve Supabase'de çalıştırılacak her SQL (şema, RLS)
  - Gözlem verisini (`data/gozlem_gunlugu.csv`, `gozlemler` tablosu) okuyan ya da yazan her kod
  - `ml/` içinde `karar` etiketini ya da eğitim/test ayrımını belirleyen kod
- **PR sonunda:** "Bitti sayılır" maddeleri sağlanınca plandaki kutuyu işaretle ve son commit'e kat. Push et, PR'ı aç (`gh` yoksa PR linkini ver), dur. Kullanıcı merge edildiğini söyleyince sıradaki PR'a geç.
- Beklenmedik bir git durumu çıkarsa (conflict, kirli çalışma alanı, `main`'den geri kalma) kendin çözmeye çalışma, dur ve sor.

Commit mesajı: `alan: ne yapıldı`, Türkçe, ilk satır en fazla 72 karakter. Alanlar: `sensor`, `kamera`, `backend`, `web`, `tools`, `ml`, `docs`, `data`. Örnek: `backend: fotograflar tablosuna aydinlatma eklendi`.

PR başlığı plandaki başlıktır. PR açıklaması:

```markdown
## Özet
- Ne değişti

## Nasıl denenir
1. Adımlar

## Notlar
- Açık sorular, elle yapılacak adımlar (Supabase'de SQL çalıştırma, karta yükleme)
```

## Klasör yapısı

```
├── firmware/
│   ├── sensor_kart/     PlatformIO; src/main.cpp, config.h, secrets.h (git'e girmez)
│   └── kamera_kart/     PlatformIO; ESP32-CAM, config.h, secrets.h (git'e girmez)
├── backend/             schema.sql, README.md (kurulum adımları, ThingSpeak alan sırası)
├── web/                 tek sayfalık statik site (HTML + JS, supabase-js, Chart.js)
├── tools/               veri_indir.py, requirements.txt
├── ml/                  ozellikler.py, ayar.json, veri_hazirla.py, regresyon.py, karar_agaci.py, README.md
├── data/
│   ├── kalibrasyon.md
│   ├── gozlem_gunlugu.csv
│   └── raw/             indirilen veri ve fotoğraflar (git'e girmez)
├── docs/                devre şeması, fotoğraflar, rapor ve sunum malzemesi
├── .env.example
├── CLAUDE.md
└── IMPLEMENTATION_PLAN.md
```

## Komutlar

İki kart da PlatformIO kullanır.

```bash
pio run -d firmware/sensor_kart                 # derle
pio run -d firmware/sensor_kart -t upload       # karta yükle (kullanıcı onayıyla)
pio device monitor -b 115200                    # seri ekran
pio run -d firmware/kamera_kart                 # kamera kartı için aynısı

pip install -r tools/requirements.txt
python tools/veri_indir.py                      # CSV + fotoğraflar → data/raw/
python ml/ozellikler.py --maske-kaydet <foto>   # tek fotoğrafta maske kontrolü
python ml/veri_hazirla.py
python ml/regresyon.py
python ml/karar_agaci.py
python -m http.server -d web 8000               # web sayfasını yerelde aç
```

## Mimari

1. **Sensör kartı bulutsuz da çalışır.** Ölçüm, durum hesabı ve LCD/LED/buzzer yerelde döner. HTTP istekleri kısa zaman aşımıyla yapılır, WiFi yokken döngüyü bloklamaz.
2. **Kart sadece `durum` 0/1/2 gönderir** (NORMAL, YAKINDA_SULA, SULA). SULAMA kartta hesaplanmaz.
3. **Kamera kartı sensör kartına bağlı değildir.** Gündüz/gece modunu Supabase'deki son `isik_yuzde`'den seçer (`ISIK_GECE_ESIK`, histerezis +5); sadece kendi `DEMO_MODU`'yla aynı `demo` değerindeki satırları okur. Veri yoksa ya da 15 dakikadan eskiyse saate göre seçer (09:00–16:00 gündüz). Gündüz ve gece 10 dakikada bir çeker. Saati NTP'den alır (`<+03>-3`); saat yokken çekim yapmaz. Her kare SD'ye yazılır; Supabase'e yüklenemeyen kare SD'de kalır. Sadece gece dosyalarının adında `_gece` eki vardır; mod `fotograflar.aydinlatma`'dadır.
4. **Supabase erişimi:** Supabase projesini ve Blynk'i Edanur kurdu; Tolga'nın da erişimi var, şemanın kaydı `backend/schema.sql`'dedir. Kartlar ve web anon anahtarını kullanır. Anon sadece insert ve select yapabilir; update ve delete yok. `service_role` anahtarı sadece Tolga'nın betiklerinde, `.env`'de durur; karta ya da web'e girmez.
5. **ML offline'dır.** Betikler `data/raw/`'dan okur. Web'deki "tahmini kalan saat" kartı SULA eşiğini ve 48 saatlik pencereyi T7'nin JSON'undan sabit olarak kullanır.
6. **Ağ:** İki kart bitkinin yanındaki eski dizüstünün (T420) mobil etkin noktasına bağlanır (192.168.137.x); T420 ev WiFi'sini paylaşır. T420 internetsiz kalınca iki kart da buluta veri gönderemez. Sensör kartı kesinti boyunca ölçümü saklamaz; bağlantı gelince sadece en son ölçümü gönderir.

## Veri kuralları (değişmez)

- **Gözlemler silinmez ve değiştirilmez.** Bunlar modelin doğru cevabıdır. Yanlış satır varsa yeni bir satır ve not eklenir.
- **Demo verisi ayrıdır.** `demo=true` ölçümler ve fotoğraflar grafiklere, timelapse'e, etiketlemeye ve modele girmez.
- **Eğitim ve test ayrımı döngüye göre yapılamıyor.** Döngü 1'de sarkmadan önceki saatlerin verisi yok, Döngü 2'de 4 günlük boşluk var (`IMPLEMENTATION_PLAN.md` > Bilinen veri durumu). Ayrım `IMPLEMENTATION_PLAN.md` > Alınan kararlar'dadır (15 Aralık): karar ağacı 4 Ara kuru parça ve A ile eğitilir, 5 Ara kuru parça ve B ile test edilir; T7'nin toprak nemi regresyonu B'yi zamana göre böler. Rastgele bölme yok.
- **Geçersiz satırlar veritabanından silinmez.** Gözlem günlüğünde geçersiz denen ölçüm ve fotoğraflar (kurulum ölçümleri, test kareleri) veri hazırlanırken dışlanır.
- **Ortama yapılan her müdahale** (sulama, ısıtıcı, taşıma, sensöre ya da kameraya dokunma) gözlem günlüğüne saatiyle yazılır.
- **Değer uydurulmaz.** Eşik ve kalibrasyon değerleri sadece `config.h`'de durur, koda sabit sayı olarak yazılmaz; değerleri `data/kalibrasyon.md`'den ya da kullanıcıdan alırsın. Test sonucu kodu çalıştırıp "beklenen" diye yazılmaz.
- **Birim sütun adındadır:** `_yuzde` (%), `_kpa`, `nem_egimi` (%/saat, son 6 saat).
- **Yaprak sıcaklığı yok.** MLX90614 arızalı çıktı (1 Aralık); `yaprak_sicaklik` ve `delta_t` şemada boş kalır, hiçbir hesapta, grafikte ya da modelde kullanılmaz. `vpd_kpa` hava sıcaklığı ve neminden hesaplanır.
- **Zaman:** veritabanında `timestamptz`; kartlar NTP ile +03. Supabase panelinde saatler UTC görünür (18:26 = 21:26).
- **Git'e girmeyenler:** `secrets.h`, `.env`, `data/raw/`, etiket klasörleri. Yeni bir anahtar ya da ortam değişkeni `.env.example`'a (ya da örnek `secrets.h`'ye) eklenir. Anahtarlar WhatsApp grubunda paylaşılmaz.
- Kod ve veritabanı adları Türkçe ve ASCII'dir (`olcumler`, `aydinlatma`, `toprak_yuzde`); ğ, ü, ş, ı, ö, ç kullanılmaz.

## Donanım (sensör kartı)

| Parça | Bağlantı | Not |
|---|---|---|
| DHT22 | DATA → GPIO 4 | 3V3 |
| Toprak nemi (HW-103) | VCC → GPIO 26, AO → GPIO 35 | Sadece ölçerken beslenir; açtıktan sonra ~200 ms bekle, sonra oku |
| LDR | AO → GPIO 34 | 3V3 |
| LCD (I2C) | SDA → 21, SCL → 22 | 0x27 ya da 0x3F, 5V (I2C hattının gerilimi kontrol edilecek); I2C'deki tek cihaz |
| RGB LED (ortak anot) | R → 27, G → 32, B → 33 | 220 Ω; uzun bacak 3V3'te, pin LOW iken renk yanar |
| Buzzer | + → GPIO 25 | |

MLX90614 arızalı olduğu için 1 Aralık'ta devreden çıkarıldı. Analog okumalar ADC1 pinlerindedir (34, 35); ADC2 WiFi açıkken çalışmaz. ESP32-CAM'de flaş GPIO4'tedir, SD kart 1-bit modda kalır.

## Sözlük

| Terim | Kodda |
|---|---|
| Ölçüm | `olcumler` (tablo) |
| Durum (kartın gönderdiği) | `durum`: 0 NORMAL, 1 YAKINDA_SULA, 2 SULA |
| Karar (modelin hedefi) | `karar`: SULA, NORMAL (YAKINDA_SULA kalan saatten gelir, etiket değildir; SULAMA modelde yok) |
| Döngü (bol sulamadan sonraki sulamaya kadar) | `dongu` |
| Aydınlatma | `aydinlatma`: `gunduz` / `gece` |
| Gözlem olayları | `sulama`, `ilk_sarkma`, `tam_solma`, `toparlandi`, `yer_degisti`, `firmware_guncellendi` |
| SULA eşiğine kalan süre (kalan saat) | `sula_esigine_saat` |
| Fotoğraf etiketi | `dik`, `hafif_sarkmis`, `solmus` |
| Buhar basıncı açığı | `vpd_kpa` |
| Sarkma oranı | `sarkma_orani` |
| Yeşillik indeksi | ExG (`exg_esik`) |
| Test modu / demo modu | `TEST_MODU`, `DEMO_MODU` |
| Gece eşiği | `ISIK_GECE_ESIK` |
