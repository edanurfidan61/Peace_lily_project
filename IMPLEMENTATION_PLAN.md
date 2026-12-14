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

13 Aralık'ta sunum 21 Aralık'a kaydı ve veri durumu netleşti (aşağıda Bilinen veri durumu). Bölüm buna göre yeniden sıralandı: önce veri, sonra model, sonra web. Eski T3, T4, T5, T10 ve timelapse bu bölümün sonundaki "Vakit kalırsa" listesinde.

### T1 Veritabanı kaydı, veri indirme ve envanter

- [x] Tamamlandı
- Hedef: 15 Aralık
- Branch: `backend/sema-veri-indir`
- PR başlığı: `backend: sema kaydi, veri indirme ve envanter`

**Yapılacaklar**
- Supabase'deki mevcut şemayı (Edanur kurdu) `backend/schema.sql`'e aktar: tablolar, sütunlar, check'ler, RLS politikaları ve Storage kuralları. Şemada değişiklik yapılmaz.
- Şemayı eski hedeflerle karşılaştır, farkları PR Notlar'ına yaz: `fotograflar.aydinlatma` (`gunduz` / `gece`), `fotograflar.demo` ve `olcumler.demo`, `gozlemler` olay tipleri, anon'a sadece select ve insert (update ve delete yok), Storage'da üzerine yazma ve silme yok. Eksik varsa düzeltme SQL'ini öner, kullanıcı onaylamadan çalıştırılmaz.
- `tools/veri_indir.py`: Supabase'den `olcumler`, `fotograflar`, `gozlemler`; ThingSpeak kanal 3607099'dan tüm kayıtlar (herkese açık, anahtar gerekmez; alanlar 1 toprak, 2 hava sıcaklığı, 3 hava nemi, 4 ışık, 7 VPD, 8 durum). Hepsi `data/raw/`'a CSV. Zamanlar +03'e çevrilir.
- SD kopyası (Drive) kullanıcı tarafından elle `data/raw/sd/`'ye konur; betik oradaki kareleri listeler, Supabase'e yüklemez.
- `tools/veri_envanteri.py`: her kaynak için saat saat veri var/yok tablosu ve boşluk listesi (`data/raw/envanter.csv`), ekrana kısa özet.
- `backend/README.md`: Supabase'i kimin kurduğu, ThingSpeak kanalı ve alan sırası.

**Bitti sayılır**
- `schema.sql` Supabase'deki şemayla aynı (kullanıcı panelden kontrol eder).
- Envanter 7 Ara 18:26 – 11 Ara 19:56 boşluğunu ve kameradaki saatlik yükleme boşluklarını gösteriyor.

### T6 ML: veri hazırlama

- [ ] Tamamlandı
- Hedef: 16 Aralık
- Branch: `ml/veri-hazirla`
- PR başlığı: `ml: olcum ve gozlemleri tek tabloda birlestir`
- **Gerekli:** T1; Bekleyen kararlar'daki eğitim/test ayrımı ve SULAMA kararları

**Yapılacaklar**
- `ml/veri_hazirla.py`: ThingSpeak ve Supabase ölçümlerini tek tabloda birleştirir. Aynı gönderim iki kaynakta varsa (zaman farkı 1 dakikadan az) bir kez sayılır.
- `nem_egimi` her satır için `toprak_yuzde`'den yeniden hesaplanır (son 6 saat, %/saat). Kartın gönderdiği değer kullanılmaz; ThingSpeak'te bu alan yok.
- Gözlemler `data/gozlem_gunlugu.csv`'den. Günlükte geçersiz denen satırlar ve aralıklar dışlanır; liste `ml/ayar.json`'da tutulur ve PR'da kullanıcıya gösterilir.
- Hedefler: `ilk_sarkmaya_saat` ve `karar` (Bekleyen kararlar'daki tanımlarla; `ESIK_YAKINDA_SAAT` parametre).
- Çıktıya `parca` (A / B, Bilinen veri durumu'na göre) ve günlükteki ısıtıcı aralıklarından `isitici` (0/1) sütunu.
- `demo=true` satırlar çıkarılır.

**Bitti sayılır**
- Tablo çıkıyor; her sulama ve ilk sarkma gözlemi doğru zamana denk geliyor; dışlanan satır sayısı yazdırılıyor (kullanıcı birkaç satırı kontrol eder).

### T7 ML: kalan saat ve toprak nemi tahmini

- [ ] Tamamlandı
- Hedef: 17 Aralık
- Branch: `ml/regresyon`
- PR başlığı: `ml: kalan saat ve toprak nemi tahmini`
- **Gerekli:** T6; eğitim/test ayrımı kararı

**Yapılacaklar**
- Kalan saat (ana yöntem): son 6 saatlik nem eğimini ilk sarkma nemine kadar uzatır. Sarkma nemi koda yazılmaz; Döngü 2'deki `ilk_sarkma` anındaki `toprak_yuzde`'den hesaplanır.
- Toprak nemi tahmini: B parçası zamana göre bölünür (ilk günler eğitim, son günler test). Lineer regresyon `toprak_yuzde`'yi ufuk kadar ileriye tahmin eder (girdiler `toprak_yuzde`, `nem_egimi`, `vpd_kpa`, `isik_yuzde`, `isitici`; ufuk parametre, varsayılan 24 saat). "Değişmez" tahminiyle karşılaştırılır; ölçü MAE (puan).
- Katsayılar ve sarkma nemi web için JSON.

**Bitti sayılır**
- Tek komutla MAE tablosu (regresyon ve "değişmez") ve kalan saat hesabı çıkıyor.

### T8 ML: karar ağacı ve firmware kuralları

- [ ] Tamamlandı
- Hedef: 18 Aralık
- Branch: `ml/karar-agaci`
- PR başlığı: `ml: karar agaci ve firmware kurallariyla karsilastirma`
- **Gerekli:** T6; SULAMA kararı

**Yapılacaklar**
- `ml/karar_agaci.py`: `DecisionTreeClassifier(max_depth=3)`, tüm etiketli satırlarla, hedef `karar`.
- Test doğruluğu değil kural karşılaştırması: ağacın kuralları ve kartın gönderdiği `durum` aynı satırlarda karışıklık matrisiyle karşılaştırılır. Döngü 2'deki `durum`'un 5 dk önceki eğimle hesaplandığı Notlar'a yazılır.
- Ağacın çizimi PNG olarak (slayt için).

**Bitti sayılır**
- Çizim ve karışıklık matrisi dosyaya yazılıyor.

### T2 Web: durum kartı ve grafikler

- [ ] Tamamlandı
- Hedef: 18 Aralık
- Branch: `web/v1`
- PR başlığı: `web: durum karti ve grafikler`

**Yapılacaklar**
- Tek sayfa, `supabase-js`: son ölçüm, durum kartı (NORMAL / YAKINDA SULA / SULA; renkler LED ile aynı: yeşil, sarı, kırmızı), son ölçüm zamanı. Son ölçüm 15 dakikadan eskiyse "veri gelmiyor" uyarısı.
- Chart.js: toprak nemi, hava sıcaklığı, hava nemi, VPD ve ışık grafikleri; "son 48 saat" ve "tüm döngü" seçenekleri.
- `demo=true` satırlar normal görünümde yok; sayfa `?demo=1` ile açılınca sadece demo satırlarını gösterir (sunum).
- Mobilde okunur.

**Bitti sayılır**
- Sayfa telefonda açılıyor; son ölçüm zamanı ve son değerler Supabase'deki son satırla aynı.

### T9 Web: tahmini kalan saat kartı

- [ ] Tamamlandı
- Hedef: 19 Aralık
- Branch: `web/kalan-saat`
- PR başlığı: `web: tahmini kalan saat karti`
- **Gerekli:** T7'nin JSON dosyası

**Yapılacaklar**
- Son ölçümden ve sabit katsayılardan tahmini kalan saat
- Durum SULA ise kart "şimdi sula" gösterir

**Bitti sayılır**
- Karttaki sayı, aynı girdilerle `regresyon.py`'nin verdiği sonuçla aynı.

### T11 ML: sonuç özeti

- [ ] Tamamlandı
- Hedef: 20 Aralık
- Branch: `ml/sonuclar`
- PR başlığı: `ml: sonuc ozeti`

**Yapılacaklar**
- Tek komutla `ml/sonuclar.md`: veri envanteri (kullanılabilir saatler, boşluklar), T7'nin MAE tablosu, T8'in karışıklık matrisi, Edge Impulse doğruluğu (varsa, kullanıcıdan).
- Sınırlamalar bölümü: tek kullanılabilir sarkma olayı, 4 günlük boşluk, taşınma ve toprak sensörünün yeniden takılması, ısıtıcı.

**Bitti sayılır**
- Özet tek komutla üretiliyor.

### Vakit kalırsa (sırayla, kullanıcı isteyince)

- Web: fotoğraf kaydırıcısı (Supabase'deki kareler; tümü / gündüz / gece filtresi; `demo=true` ayrı). Gözlem formu yok, gözlemler CSV'de.
- `tools/timelapse.py`: SD kopyasından gündüz kareleriyle video (ffmpeg); `demo=true` ve günlükte geçersiz denen kareler hariç.
- ML: beyaz kağıt ve gündüz/gece ayarı (eski T3; Edanur'dan referans koordinatları gerekir).

Kesildi: tüm veriyi CSV indirme düğmesi (eski T10; `veri_indir.py` zaten CSV veriyor). Eski T4 grafikleri T2'ye katıldı.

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

### E5 Sensör kartı: yeni eşikler ve ertelenen düzeltmeler

- [ ] Tamamlandı
- Hedef: kod 19 Aralık; karta sunum sabahı E6 ile tek yükleme (Döngü 2 sunuma kadar sürüyor)
- Branch: `sensor/yeni-esikler`
- PR başlığı: `sensor: yeni esikler ve ertelenen duzeltmeler`
- **Gerekli:** Tolga'dan `ESIK_SULA_YUZDE`, `ESIK_YAKINDA_YUZDE`, `ESIK_YAKINDA_SAAT` (T8 sonrası, 19 Aralık)

**Yapılacaklar**
- `config.h`'de üç eşik
- `durumBelirle`: eğim güncellenince `durum` ve `sulaEsigineSaat` yeniden hesaplanır (#3 incelemesi)
- LCD satırları 16 karakteri aşmaz (#2 incelemesi)
- `BLYNK_TOKEN` boşsa Blynk gönderimi atlanır (#2 incelemesi)

**Bitti sayılır**
- Yükleme kontrol listesi tamam; LCD yeni eşiklere göre doğru durumu gösteriyor.

### E6 İki kart: demo modu

- [ ] Tamamlandı
- Hedef: kod 19 Aralık; karta sunum sabahı (21 Aralık) E5 ile tek yükleme
- Branch: `sensor/demo-modu`
- PR başlığı: `sensor: demo modu ve hotspot`
- **Gerekli:** Telefon hotspot adı ve şifresi (`secrets.h`)

**Yapılacaklar**
- Varsa mevcut `DEMO_MODU`'nu doğrula, yoksa ekle: sensör kartı 20 saniyede bir ölçer ve `demo=true` gönderir; kamera kareleri `demo=true`
- Hotspot iki kartın WiFiMulti listesinde
- Hotspot kapanınca LCD/LED/buzzer çalışmaya devam eder
- Sunum sabahı yüklemesi Döngü 2'de karta girmemiş commit'leri de taşır (#4: WDT 60 sn, ThingSpeak "0" kontrolü; #5: saate göre 09:00–16:00, demo filtresi). Yüklemeden önce iki kartta çalışan sürüme tag atılır.

**Bitti sayılır**
- Hotspot ile veri geliyor; hotspot kapatılınca yerel ekran ve LED çalışıyor (kullanıcı dener).

---

## Sıraya alınmamış işler

- SULAMA kararını canlı göstermek: laptopta son fotoğrafı periyodik işleyip sonucu bir tabloya yazan betik. Vakit kalırsa, kullanıcı isteyince.

## Bilinen veri durumu

Ayrıntı ve saatler `data/gozlem_gunlugu.csv`'de. Saatler +03.

- **Döngü 1** (son sulama ~27–28 Kas, saat bilinmiyor): ilk sarkma 1 Ara 19:12, tam solma 5 Ara 14:30. Buluta kayıt ThingSpeak'te 4 Ara 16:45'te (4 Ara 21:37 – 5 Ara 11:45 boşluk), Supabase'de 7 Ara 17:00'de başladı. Sarkmadan önceki saatlerin verisi yok.
- **Döngü 2** 5 Ara 14:51'de 400 ml sulamayla başladı, sunuma kadar sürüyor.
  - **A parçası:** 5 Ara 14:51 – 7 Ara 18:26. Ölçümler ThingSpeak'te; Supabase'de sadece son 1,5 saat.
  - **Boşluk:** 7 Ara 18:26 – 11 Ara 19:56. T420 interneti paylaşmadı; iki karttan da veri yok, kamera da çekmedi.
  - 11 Ara 18:00'de düzenek dedenin katına taşındı, toprak sensörü yeniden takıldı. 11 Ara 19:56–21:54 kurulum ölçümleri geçersiz. A ve B'nin toprak yüzdeleri aynı ölçekte değil.
  - **B parçası:** 11 Ara 21:54'ten sunuma kadar (Supabase ve ThingSpeak). İlk sarkma 12 Ara 00:45 (taşınmanın etkisi olabilir).
  - 13 Ara 21:24'ten itibaren ısıtıcı kullanılıyor; açma/kapama saatleri günlükte.
- **Fotoğraflar:** SD'de 5 Ara 14:14'ten itibaren (7 Ara 23:30 – 11 Ara 20:23 arası kare yok); 5–7 Ara gece kareleri siyah. Supabase'e yükleme 11 Ara 20:24'te başladı; `fotograflar` id 1–32 test kareleri. Supabase'deki saatlik boşluklar yükleme hatası; o kareler SD'de. SD'nin tamamı Drive'da.

## Alınan kararlar

- 1 Aralık: MLX90614 arızalı çıktı. Yaprak sıcaklığı ve ΔT projeden çıkarıldı; modelde, web'de ve sunumda yok. Şemada sütunlar boş kalır.
- 11 Aralık: Kamera gündüz ve gece 10 dakikada bir çeker; gece kazancı 30.
- 13 Aralık: Sunum 21 Aralık'a kaydı. Döngü 2 sunuma kadar sürer, 3. döngü yok. Sonraki sulama sunumda canlı yapılır; bitki daha önce tamamen solarsa sulanır ve Döngü 2 orada biter.
- 13 Aralık: Döngü 2 boyunca kartlara yükleme yok; ertelenen değişiklikler sunum sabahı tek yüklemede (E5, E6).
- 13 Aralık: Kamera, Supabase verisi yokken saate göre 09:00–16:00'ı gündüz sayar. Işık sorgusu kendi `DEMO_MODU`'yla aynı `demo` değerindeki satırları okur.
- 13 Aralık: RGB LED ortak anot (`CLAUDE.md` düzeltildi).
- 13 Aralık: Birleştirme: inceleyen Approve verir, PR'ı açan kişi birleştirir ve dalı siler.
- 13 Aralık: Döngü 2'de `durum` 5 dk önceki eğimle hesaplandı (`durumBelirle` gecikmesi); düzeltme E5'te.
- 13 Aralık: Supabase'e yüklenemeyen kareler tekrar yüklenmez; ML ve timelapse SD kopyasını kullanır.
- 14 Aralık: 12 Aralık'taki "oda ısıtılmayacak" kararı değişti. Isıtıcı her gün ~19:00'da kademe 2 (1800 W) ile açılır, 1–1,5 saat çalışır (Edanur).

## Bekleyen kararlar

Bir karara ihtiyaç duyarsan tahmin etme, sor.

- **Eğitim/test ayrımı** (Tolga'nın önerisi, 13 Aralık; Edanur'un onayı bekleniyor): Döngüye göre test yapılamıyor; kullanılabilir tek sarkma olayı var. T7'de B parçası zamana göre bölünür ve "değişmez" tahminiyle karşılaştırılır; T8 test doğruluğu değil kural karşılaştırması olarak sunulur. Sınırlama sunumda açıkça söylenir.
- **SULAMA modele girecek mi?** Öneri: girmez, sunumda tek olay olarak anlatılır. Sensörler SULAMA'yı NORMAL'den ayıramaz (ikisinde de toprak ıslak); 5–6 Ara için kullanılabilir kare az.
- **T420'nin yeri:** Isıtıcı açıkken WiFi sinyali -82 dBm'den -92/-96 dBm'e düştü. T420'nin, ev WiFi'sini kaybetmeden kartlara yaklaştırılması değerlendirilecek.
- `ESIK_YAKINDA_SAAT`: YAKINDA_SULA ilk sarkmadan kaç saat önce başlar? Edanur 1–2 saat, Tolga 6–12 saat önerdi; kartta şu an 24 saat. 1–2 saat döngü başına sadece 12–24 örnek verir.
- `karar` tanımları (T6 ve T8 bunlara göre yazılır):
  - SULA: ilk sarkmadan sulamaya kadar
  - YAKINDA_SULA: ilk sarkmadan önceki `ESIK_YAKINDA_SAAT` saat
  - SULAMA: sulamadan sonra bitki henüz toparlanmamışken (toprak ıslak, yaprak sarkmış)
  - NORMAL: geri kalan
- Rapor teslim tarihi ve formatı (hocaya sorulacak)
