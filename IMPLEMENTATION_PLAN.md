# Barış Çiçeği IoT — Uygulama Planı

Bu dosya Claude Code içindir. Kod PR'larının sırasını kişi kişi tanımlar. Kurallar ve git akışı: `CLAUDE.md`. Tarihler ekibin plan dokümanından (v2) gelir; tarih kayarsa önce orası, sonra burası güncellenir.

## Nasıl kullanılır

- Her kişinin bölümü ayrı sıradır. Kişinin bölümündeki işaretlenmemiş ilk PR sıradakidir.
- "Gerekli" satırı olan bir PR'ın girdisi yoksa kullanıcıdan iste. Girdi gelene kadar o PR bekletilip sıradakine geçilebilir.
- Her PR'da sadece "Yapılacaklar" yapılır. Başka bir şey gerekiyorsa sor.
- Sulama, etiketleme, kalibrasyon ölçümü, Edge Impulse eğitimi ve Blynk şablonu gibi kod dışı işler burada değil, plan dokümanındadır.
- Planda değişiklik (PR bölme, sıra değiştirme) gerekirse önce kullanıcıya öner.

---

## Tolga

### T1 Veritabanı: aydınlatma, demo, firmware olayı ve erişim kuralları

- [ ] Tamamlandı
- Hedef: 30 Kasım (kamera 2 Aralık'ta yüklemeye başlıyor)
- Branch: `backend/aydinlatma-demo-rls`
- PR başlığı: `backend: aydinlatma, demo, firmware olayi ve RLS`

**Yapılacaklar**
- `backend/schema.sql`: `fotograflar.aydinlatma` (text, sadece `gunduz` / `gece`, check), `fotograflar.demo` (boolean, not null, default false)
- `gozlemler` olay tipine `firmware_guncellendi`
- `olcumler.yaprak_sicaklik` ve `olcumler.delta_t` nullable olur (MLX90614 çıkarıldı, kart bu alanları göndermez); sütunlar silinmez
- RLS: `olcumler`, `fotograflar`, `gozlemler` için anon'a sadece select ve insert; update ve delete politikası yok. Storage `fotograflar` deposunda anon sadece yükleme ve okuma; üzerine yazma ve silme yok.
- Mevcut veritabanı için ayrı bir migration SQL'i (kullanıcı SQL Editor'de çalıştırır)
- `tools/veri_indir.py`: `aydinlatma` ve `demo` sütunlarını da `fotograflar.csv`'ye yazar
- `backend/README.md`: kısa not

**Bitti sayılır**
- Migration Supabase'de çalıştırılmış (kullanıcı onaylar).
- Anon anahtarla `curl` ile insert başarılı; update ve delete hata veriyor.
- `veri_indir.py` yeni sütunlarla çalışıyor.

### T2 Web v1: durum kartı ve toprak nemi grafiği

- [ ] Tamamlandı
- Hedef: 2 Aralık
- Branch: `web/v1`
- PR başlığı: `web: durum karti ve toprak nemi grafigi`
- **Gerekli:** `olcumler`'de gerçek satırlar (1 Aralık)

**Yapılacaklar**
- Tek sayfa: `supabase-js` ile son ölçüm, Chart.js ile toprak nemi grafiği
- Durum kartı: NORMAL / YAKINDA SULA / SULA, renkler LED ile aynı (yeşil, sarı, kırmızı); son ölçüm zamanı
- `demo=true` satırlar normal grafikte gösterilmez
- Mobilde okunur

**Bitti sayılır**
- Sayfa telefonda açılıyor; son ölçüm zamanı Supabase'deki son satırla aynı.

### T3 ML: beyaz kağıt ve gündüz/gece ayarı

- [ ] Tamamlandı
- Hedef: 3 Aralık
- Branch: `ml/beyaz-kagit-gunduz-gece`
- PR başlığı: `ml: beyaz kagit ve gunduz/gece ayari`
- **Gerekli:** Edanur'dan referans koordinatları (gündüz ve gece: bitki kutusu, beyaz kağıt kutusu, saksı ağzı y) ve referans fotoğrafların dosya adları (3 Aralık 12:00)

**Yapılacaklar**
- `ml/ozellikler.py`: gri kart yerine mat beyaz kağıt referansı (`GRI_HEDEF` yerine her mod için `beyaz_hedef`); kağıt 255'e patlamışsa uyarı
- Fotoğrafın modu dosya adındaki `_gunduz` / `_gece` ekinden; çıktı CSV'sine `aydinlatma` sütunu; `demo=true` kareler atlanır
- `ml/ayar.json`: `gunduz` ve `gece` blokları (`beyaz_kagit_kutusu`, `bitki_kutusu`, `saksi_agzi_y`, `beyaz_hedef`, `exg_esik`, `referans_alan_px`, `referans_yukseklik_px`)
- `ml/README.md`

**Bitti sayılır**
- İki referans fotoğrafta `--maske-kaydet` çıktısı bitkiyi doğru ayırıyor (kullanıcı görsel olarak onaylar).

### T4 Web: sıcaklık, nem, VPD ve ışık grafikleri

- [ ] Tamamlandı
- Hedef: 4 Aralık
- Branch: `web/grafikler`
- PR başlığı: `web: sicaklik, nem, VPD ve isik grafikleri`

**Yapılacaklar**
- Hava sıcaklığı, hava nemi, VPD ve ışık grafikleri (yaprak sıcaklığı ve ΔT yok)
- "Son 48 saat" ve "tüm döngü" seçenekleri

**Bitti sayılır**
- Grafiklerdeki son değerler Supabase'deki son satırla aynı.

### T5 Web: fotoğraf kaydırıcısı ve gözlem formu

- [ ] Tamamlandı
- Hedef: 5 Aralık
- Branch: `web/foto-gozlem`
- PR başlığı: `web: foto kaydiricisi ve gozlem formu`

**Yapılacaklar**
- Son fotoğraf ve zaman kaydırıcısı; filtre: tümü / sadece gündüz / sadece gece; `demo=true` kareler ayrı
- Fotoğraf adresi `${SUPABASE_URL}/storage/v1/object/public/fotograflar/${dosya_yolu}`
- Gözlem formu → `gozlemler`: sulama (+ ml), ilk_sarkma, tam_solma, toparlandi, yer_degisti, firmware_guncellendi, not
- Form sadece ekler; düzenleme ve silme yok

**Bitti sayılır**
- Formdan eklenen satır Supabase'de görünüyor; gece filtresi sadece gece karelerini gösteriyor.

### T6 ML: veri hazırlama

- [ ] Tamamlandı
- Hedef: 7 Aralık
- Branch: `ml/veri-hazirla`
- PR başlığı: `ml: olcum, foto ve gozlemleri tek tabloda birlestir`
- **Gerekli:** `data/gozlem_gunlugu.csv` (Döngü 1, 5 Aralık öncesi gözlemler)

**Yapılacaklar**
- `ml/veri_hazirla.py`: 5 dakikalık ölçümler + en yakın fotoğrafın özellikleri, etiketi ve `aydinlatma`'sı + gözlemlerden hedefler (`ilk_sarkmaya_saat`, `karar`)
- Gözlemler iki kaynaktan: 5 Aralık öncesi `data/gozlem_gunlugu.csv`, sonrası `gozlemler` tablosu; çakışan satırlar bir kez sayılır
- `demo=true` satırlar çıkarılır
- `karar` etiketi "Bekleyen kararlar"daki tanımlarla; `ESIK_YAKINDA_SAAT` netleşene kadar parametre

**Bitti sayılır**
- Döngü 1 için tablo çıkıyor; her sulama ve ilk sarkma gözlemi tabloda doğru zamana denk geliyor (kullanıcı birkaç satırı kontrol eder).

### T7 ML: regresyon

- [ ] Tamamlandı
- Hedef: 8 Aralık
- Branch: `ml/regresyon`
- PR başlığı: `ml: ilk sarkmaya kalan saat regresyonu`

**Yapılacaklar**
- `ml/regresyon.py`: girdiler `toprak_yuzde`, `nem_egimi`, `vpd_kpa`, `isik_yuzde`; hedef `ilk_sarkmaya_saat`
- Döngü 1 eğitim, Döngü 2 test; ölçü MAE (saat)
- Basit yöntemle karşılaştırma: nem eğimini sarkma nemine kadar uzatmak
- Katsayıları web'in kullanacağı biçimde (JSON) yazar

**Bitti sayılır**
- Döngü 1 ile eğitim çalışıyor; Döngü 2 gelince MAE ve karşılaştırma tek komutla çıkıyor.

### T8 ML: karar ağacı

- [ ] Tamamlandı
- Hedef: 9 Aralık
- Branch: `ml/karar-agaci`
- PR başlığı: `ml: karar agaci ve firmware kurallariyla karsilastirma`

**Yapılacaklar**
- `ml/karar_agaci.py`: `DecisionTreeClassifier(max_depth=3)`, hedef `karar` (SULAMA dahil)
- Firmware kurallarıyla karşılaştırma: doğruluk ve karışıklık matrisi (Döngü 2'de tek kural seti, firmware dondurulduğu için)
- Ağacın çizimi PNG olarak (slayt için)

**Bitti sayılır**
- Döngü 1 ile çalışıyor; çizim ve karışıklık matrisi dosyaya yazılıyor.

### T9 Web: tahmini kalan saat kartı

- [ ] Tamamlandı
- Hedef: 9 Aralık
- Branch: `web/kalan-saat`
- PR başlığı: `web: tahmini kalan saat karti`
- **Gerekli:** T7'nin katsayı dosyası

**Yapılacaklar**
- Son ölçümden ve sabit katsayılardan tahmini kalan saat
- Durum SULA ise kart "şimdi sula" gösterir

**Bitti sayılır**
- Karttaki sayı, aynı girdilerle `regresyon.py`'nin verdiği sonuçla aynı.

### T10 Web: tüm veriyi indir

- [ ] Tamamlandı
- Hedef: 10 Aralık
- Branch: `web/csv-indir`
- PR başlığı: `web: tum veriyi CSV olarak indir`

**Yapılacaklar**
- "Tüm veriyi indir (CSV)" düğmesi: `olcumler` ve `gozlemler`

**Bitti sayılır**
- İnen CSV'nin satır sayısı Supabase'dekiyle aynı.

### T11 ML: Döngü 2 test sonuçları ve timelapse

- [ ] Tamamlandı
- Hedef: 11–12 Aralık
- Branch: `ml/test-sonuclari`
- PR başlığı: `ml: dongu 2 test sonuclari ve timelapse`
- **Gerekli:** Döngü 2 etiketleri (11 Aralık 12:00), Edge Impulse doğruluk sonuçları (kullanıcıdan)

**Yapılacaklar**
- Tek komutla: regresyon MAE, karar ağacı karışıklık matrisi, Edge Impulse doğruluğu (gündüz ve gece ayrı) tek bir özet tabloda (`ml/sonuclar.md`)
- `tools/timelapse.py`: Döngü 1 kareleri, gündüz ve gece ayrı iki video (ffmpeg); `demo=true` hariç

**Bitti sayılır**
- Özet tablo ve iki video üretiliyor.

---

## Edanur

### E1 Sensör kartı: kalibrasyon değerleri

- [ ] Tamamlandı
- Hedef: 1 Aralık
- Branch: `sensor/kalibrasyon`
- PR başlığı: `sensor: kalibrasyon degerleri girildi`
- **Gerekli:** `TEST_MODU 1` ölçümleri (toprak kuru/ıslak ham değer, LDR yönü, LED tipi, buzzer tipi), LCD I2C adresi

**Yapılacaklar**
- `config.h`: `TOPRAK_HAM_KURU`, `TOPRAK_HAM_ISLAK`, `LDR_TERS`, LED ortak anot/katot, buzzer aktif/pasif, LCD adresi
- Toprak sensörü GPIO26'dan besleniyor ve okumadan önce ~200 ms bekleniyor mu kontrol et; yoksa ekle
- MLX90614'ü koddan çıkar (arızalı, 1 Aralık): kütüphane, okuma ve LCD'deki satırı. Kart `yaprak_sicaklik` ve `delta_t` göndermez; ThingSpeak field5 ve field6 boş kalır (alan sırası değişmez)
- `vpd_kpa` hava sıcaklığı ve hava neminden hesaplanmalı; yaprak sıcaklığı kullanılıyorsa hava sıcaklığına çevir
- `data/kalibrasyon.md`: değerler ve nasıl ölçüldükleri

**Bitti sayılır**
- `TEST_MODU 0` ile WiFi açıkken seri ekranda toprak nemi ve ışık mantıklı (kullanıcı çıktıyı yapıştırır).
- ThingSpeak ve Supabase'de satır görünüyor.

### E2 Kamera: NTP, ışığa göre mod ve gece flaşlı çekim

- [ ] Tamamlandı
- Hedef: 2 Aralık
- Branch: `kamera/ntp-mod-flas`
- PR başlığı: `kamera: NTP, isiga gore mod ve gece flasli cekim`
- **Gerekli:** T1 birleştirilmiş olmalı (`aydinlatma` ve `demo` sütunları)

**Yapılacaklar**
- NTP: `configTzTime("<+03>-3", "pool.ntp.org", "time.google.com")`; senkron olmadan (yıl < 2026) çekim yok, 10 sn arayla tekrar
- Her çekimden önce Supabase'den `olcumler`'in son satırı (`select=zaman,isik_yuzde&order=zaman.desc&limit=1`); `isik_yuzde < ISIK_GECE_ESIK` gece, `> ISIK_GECE_ESIK + 5` gündüz, arada önceki mod; istek başarısız ya da son satır 15 dakikadan eskiyse saate göre (09:00–16:00 gündüz)
- Gündüz: 5 dakikada bir, flaşsız, otomatik pozlama/kazanç/beyaz dengesi açık, `GUNDUZ_AE_SEVIYE`
- Gece: 30 dakikada bir; flaş GPIO4 PWM (`FLAS_GUCU_YUZDE`, başlangıç 15), çekimden 300 ms önce yanar, ilk 2 kare atılır, çekimden sonra söner; pozlama/kazanç/beyaz dengesi elle (`GECE_POZLAMA`, `GECE_KAZANC`)
- Dosya adı sonu `_gunduz` / `_gece`; `fotograflar` satırına `aydinlatma` ve `DEMO_MODU 1` ise `demo=true`
- SD kart 1-bit modda kalır
- `CLAUDE.md`'deki kamera açıklaması güncel kalır

**Bitti sayılır**
- Dosya adlarında doğru tarih ve saat var; gündüz ve gece kareleri Supabase'de doğru `aydinlatma` ile görünüyor (kullanıcı onaylar).

### E3 Kamera: kalibrasyon değerleri

- [ ] Tamamlandı
- Hedef: 3 Aralık
- Branch: `kamera/kalibrasyon`
- PR başlığı: `kamera: gunduz ve gece kalibrasyon degerleri`
- **Gerekli:** 2 Aralık gündüz ve gece kalibrasyonunun sonuçları, `ISIK_GECE_ESIK`

**Yapılacaklar**
- `config.h`: `GUNDUZ_AE_SEVIYE`, `FLAS_GUCU_YUZDE`, `GECE_POZLAMA`, `GECE_KAZANC`, `ISIK_GECE_ESIK`
- `data/kalibrasyon.md`: kalibrasyon tablosu (tarih, mod, flaş gücü, pozlama, kağıt RGB ortalaması, `isik_yuzde`, referans fotoğraf)

**Bitti sayılır**
- İlk iki gecenin karelerinde kağıdın RGB ortalaması 200–235 arasında (kullanıcı ölçer).

### E4 Sensör kartı: Döngü 1 eşikleri ve Blynk

- [ ] Tamamlandı
- Hedef: 7 Aralık (Döngü 2 başlamadan, tek yükleme)
- Branch: `sensor/dongu1-esikler-blynk`
- PR başlığı: `sensor: dongu 1 esikleri ve Blynk`
- **Gerekli:** Döngü 1'den eşik değerleri, Blynk cihaz token'ı (6 Aralık, `secrets.h`'ye)

**Yapılacaklar**
- `config.h`: `ESIK_SULA_YUZDE`, `ESIK_YAKINDA_YUZDE`
- `HEDEF_BLYNK 1`; V0–V6 ve `yakinda_sula` / `sula` olayları mevcut `blynkGonder` sırasıyla
- Blynk bağlantısı yoksa yerel çalışma ve diğer gönderimler etkilenmez

**Bitti sayılır**
- Yükleme kontrol listesi tamam (tag, seri ekran, Supabase, ThingSpeak, LCD); Blynk'te değerler görünüyor.
- Bundan sonra 11 Aralık'a kadar firmware değişmez.

### E5 Sensör kartı: yeni eşikler

- [ ] Tamamlandı
- Hedef: 11 Aralık (Döngü 2 bittikten sonra, ölçülü sulamadan önce)
- Branch: `sensor/yeni-esikler`
- PR başlığı: `sensor: modelden gelen yeni esikler`
- **Gerekli:** Tolga'dan `ESIK_SULA_YUZDE`, `ESIK_YAKINDA_YUZDE`, `ESIK_YAKINDA_SAAT` (10 Aralık); Döngü 2 bitmiş olmalı

**Yapılacaklar**
- `config.h`'de üç eşik

**Bitti sayılır**
- Yükleme kontrol listesi tamam; LCD yeni eşiklere göre doğru durumu gösteriyor.

### E6 İki kart: demo modu

- [ ] Tamamlandı
- Hedef: 12 Aralık
- Branch: `sensor/demo-modu`
- PR başlığı: `sensor: demo modu ve hotspot`
- **Gerekli:** Telefon hotspot adı ve şifresi (`secrets.h`)

**Yapılacaklar**
- Varsa mevcut `DEMO_MODU`'nu doğrula, yoksa ekle: sensör kartı 20 saniyede bir ölçer ve `demo=true` gönderir; kamera kareleri `demo=true`
- Hotspot iki kartın WiFiMulti listesinde
- Hotspot kapanınca LCD/LED/buzzer çalışmaya devam eder

**Bitti sayılır**
- Hotspot ile veri geliyor; hotspot kapatılınca yerel ekran ve LED çalışıyor (kullanıcı dener).

---

## Sıraya alınmamış işler

- SULAMA kararını canlı göstermek: laptopta son fotoğrafı periyodik işleyip sonucu bir tabloya yazan betik. Vakit kalırsa, kullanıcı isteyince.

## Alınan kararlar

- 1 Aralık: MLX90614 arızalı çıktı. Yaprak sıcaklığı ve ΔT projeden çıkarıldı; modelde, web'de ve sunumda yok. Şemada sütunlar boş kalır.

## Bekleyen kararlar

Bir karara ihtiyaç duyarsan tahmin etme, sor.

- `ESIK_YAKINDA_SAAT`: YAKINDA_SULA ilk sarkmadan kaç saat önce başlar? Edanur 1–2 saat, Tolga 6–12 saat önerdi. 1–2 saat döngü başına sadece 12–24 örnek verir.
- `karar` tanımları (T6 ve T8 bunlara göre yazılır):
  - SULA: ilk sarkmadan sulamaya kadar
  - YAKINDA_SULA: ilk sarkmadan önceki `ESIK_YAKINDA_SAAT` saat
  - SULAMA: sulamadan sonra bitki henüz toparlanmamışken (toprak ıslak, yaprak sarkmış)
  - NORMAL: geri kalan
- Rapor teslim tarihi ve formatı (30 Kasım'da hocaya sorulacak)
- PlatformIO kullanıldığı varsayıldı; Arduino IDE ise `CLAUDE.md` > Komutlar güncellenir.
