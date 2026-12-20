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

15 Aralık'ta karar ağacı asıl karar modeli oldu (Alınan kararlar). Kalan saat ağacın SULA eşiğini kullandığı için T8 (ağaç) T7'den (kalan saat ve kart için başlık dosyası) önceye alındı.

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

- [x] Tamamlandı
- Hedef: 16 Aralık
- Branch: `ml/veri-hazirla`
- PR başlığı: `ml: olcum ve gozlemleri tek tabloda birlestir`
- **Gerekli:** T1

**Yapılacaklar**
- `ml/veri_hazirla.py`: ThingSpeak ve Supabase ölçümlerini tek tabloda birleştirir. Aynı gönderim iki kaynakta varsa (zaman farkı 1 dakikadan az) bir kez sayılır.
- `nem_egimi` her satır için `toprak_yuzde`'den yeniden hesaplanır (son 6 saat, %/saat; tanım Alınan kararlar'da). Kartın gönderdiği değer kullanılmaz; ThingSpeak'te bu alan yok.
- Gözlemler `data/gozlem_gunlugu.csv`'den. Günlükte geçersiz denen satırlar ve aralıklar dışlanır; liste `ml/ayar.json`'da gerekçesiyle tutulur ve PR'da kullanıcıya gösterilir. 12 Ara 00:45 `ilk_sarkma` etiket başlangıcı sayılmaz; günlükten silinmez, `ayar.json`'da gerekçesiyle dışlanır.
- Hedef: `karar` (SULA / NORMAL), Alınan kararlar'daki aralıklarla. 5 Ara 14:51 – 6 Ara 08:40 dışlanır. B'de fotoğrafla doğrulanan yeni bir sarkma olursa zamanı `ayar.json`'a girilir; ondan sonrası SULA. B'de sunumdan önce sulanırsa sulamadan `toparlandi`'ya kadar dışlanır, sonrası NORMAL. YAKINDA_SULA etiket değildir (T7).
- Çıktıya `parca` (4 Ara kuru, 5 Ara kuru, A, B), `bolum` (eğitim: 4 Ara kuru ve A; test: 5 Ara kuru ve B) ve günlükteki ısıtıcı aralıklarından `isitici` (0/1) sütunu.
- `demo=true` satırlar çıkarılır.

**Bitti sayılır**
- Tablo çıkıyor; etiket aralıklarının sınırları Alınan kararlar'daki saatlerle ve günlükteki olaylarla aynı; parça parça satır sayısı ve dışlanan satır sayısı yazdırılıyor (kullanıcı birkaç satırı kontrol eder).

### T8 ML: karar ağacı

- [x] Tamamlandı
- Hedef: 17 Aralık
- Branch: `ml/karar-agaci`
- PR başlığı: `ml: karar agaci ve kart kuraliyla karsilastirma`
- **Gerekli:** T6

**Yapılacaklar**
- `ml/karar_agaci.py`: asıl karar modeli. `DecisionTreeClassifier(max_depth=3, class_weight="balanced")`; girdiler `toprak_yuzde`, `nem_egimi`, `vpd_kpa`, `isik_yuzde`; hedef `karar` (SULA / NORMAL).
- Eğitim: 4 Ara kuru parça ve A. Test: 5 Ara kuru parça ve B. Test için karışıklık matrisi ve doğruluk.
- Eksik değer desteğiyle eğitilir: girdisi boş olan satır atılmaz (A'da VPD 365 satırın 350'sinde boş).
- Ağaç `toprak_yuzde` dışında bir değişkenle bölüyorsa çıktıda ve PR'da açıkça yazılır. Bölme dönem farkını izliyorsa (A'da VPD eksik = NORMAL, kuru parçada eğim 0 = SULA gibi) bu raporlanır, o girdi çıkarılır ve ağaç yeniden eğitilir. Karar toprağa dayanmalı.
- SULA eşiği: ağacın SULA'yı ayırdığı `toprak_yuzde` değeri. Birden fazla toprak bölmesi varsa hangisinin eşik olduğu kullanıcıya sorulur.
- Ek tablo: kartın gönderdiği `durum` ile `karar` aynı satırlarda karışıklık matrisiyle karşılaştırılır. Döngü 2'deki `durum`'un 5 dk önceki eğimle hesaplandığı Notlar'a yazılır.
- Karta gidecek son model: değerlendirme zamana göre bölmeyle kalır; C başlık dosyası için ağaç tüm etiketli veriyle (B dahil) ayrıca eğitilir. Kalan saat, web ve kart bu son modelin eşiğini kullanır.
- Son modelin ağacı ve SULA eşiği JSON olarak (T7 ve web için), iki modelin çizimi PNG olarak (slayt için).
- Rapor (`ml/cikti/karar_agaci_rapor.md`): iki modelin toprak eşiği ve eğitimdeki en düşük NORMAL değer; B'nin son değeri, son 48 saatteki eğimi ve bu eğimle her eşiğe iniş tarihi.
- PR Notlar'ına: ağacın toprak eşiği %0 ile en düşük NORMAL değer arasındaki boşluğun ortasıdır; o aralıkta veri yok. Test başarısı bu yüzden yüksek çıkar, eşiğin doğruluğunu göstermez. Eşik yorumlanırken not olarak: günlükte 1 Ara 14:29'da toprak ~%7 iken bitki dikti, sarkma birkaç saat sonra geldi (eğitim verisi değil; sensör sonradan yeniden takıldı).
- Son model tüm etiketli veriyle (B dahil, en son veri) yeniden eğitilir: 19 Aralık prova, son eğitim 20 Aralık akşamı (T7'deki başlık dosyasıyla birlikte). Bitki 20'sinde sarkarsa kart bu güncel modelle gider.

**Bitti sayılır**
- Tek komutla test karışıklık matrisi, kart karşılaştırma tablosu, JSON ve PNG dosyaya yazılıyor.

### T7 ML: kalan saat, toprak nemi tahmini ve kart için başlık dosyası

- [x] Tamamlandı
- Hedef: 18 Aralık (başlık dosyası: 19 Aralık prova, son hali 20 Aralık akşamı Edanur'a)
- Branch: `ml/regresyon`
- PR başlığı: `ml: kalan saat, toprak nemi tahmini ve kart basligi`
- **Gerekli:** T8 (ağaç ve SULA eşiği)

**Yapılacaklar**
- Kalan saat: seçilen penceredeki toprak eğimini son modelin (T8, tüm etiketli veri) SULA eşiğine kadar uzatır (toprağın eşiğe inmesine kalan saat). Pencere, eğim uzatmanın testte en düşük MAE'yi verdiği penceredir (6, 12, 24, 48 saat arasından); `regresyon.json`'a ve `karar_modeli.h`'ye sabit olarak yazılır. Pencerenin en az %75'i dolu değilse kalan saat boş kalır. Kalan saat `ESIK_YAKINDA_SAAT`'in (24) altına inince YAKINDA_SULA. Hesap kartın bugünkü `sulaEsigineSaat` hesabıyla aynı biçimde yapılır.
- Toprak nemi tahmini: B parçası zamana göre bölünür (son %30 test; eğitim, bölme anından ufuk kadar önce biter). Lineer regresyon `toprak_yuzde`'yi ufuk kadar ileriye tahmin eder (girdiler `toprak_yuzde`, `nem_egimi`, `vpd_kpa`, `isik_yuzde`, `isitici`; ufuk parametre, varsayılan 24 saat). "Değişmez" ve "eğim uzatma" (o anki eğim × ufuk; kartın kalan saat yöntemi; 6, 12, 24 ve 48 saatlik pencerelerle ayrı satırlar) tahminleriyle karşılaştırılır; ölçü MAE (puan). Testte yöntemler aynı satırlarda karşılaştırılır.
- Kart için C başlık dosyası: son model (T8'in tüm etiketli veriyle eğittiği ağaç) ve kalan saat hesabı. Eksik değerler (`NAN`) sklearn'ün ağacıyla aynı dala gider. Bilgisayarda bir C derleyicisiyle derlenir ve tüm satırlarda, boş girdili satırlar dahil, sklearn'ün ağacı ve Python'daki kalan saatle aynı sonucu verdiği test edilir. 19 Aralık prova: son model en son veriyle yeniden eğitilir, başlık dosyası üretilir, test çalıştırılır ve dosya Edanur'a verilir (E5 kodu bununla denenir). 20 Aralık akşamı aynısı son kez yapılır; karta sunum sabahı yüklenen dosya bu son haldir. Bitki 20'sinde sarkarsa kart bu güncel modelle gider.
- SULA eşiği ve regresyon katsayıları web için JSON.
- 19 Aralık provasında `kart_basligi.py`'nin ürettiği başlık açıklaması E5'in yeni haline göre düzeltilir: kartta YAKINDA_SULA ve tampon yok, kart sadece `agacSulaMi`'yi kullanır; `sulaEsigineSaat` web ve sonraki kullanım için.

**Bitti sayılır**
- Tek komutla MAE tablosu (regresyon, "değişmez" ve "eğim uzatma") ve kalan saat hesabı çıkıyor.
- Başlık dosyası testi tüm satırlarda farksız geçiyor; dosya Edanur'a iletildi.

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

### T11 ML: sonuç özeti

- [x] Tamamlandı
- Hedef: 20 Aralık
- Branch: `ml/sonuclar`
- PR başlığı: `ml: sonuc ozeti`

**Yapılacaklar**
- Tek komutla `ml/sonuclar.md`: veri envanteri (kullanılabilir saatler, boşluklar), T7'nin MAE tablosu, T8'in karışıklık matrisi, Edge Impulse doğruluğu (varsa, kullanıcıdan).
- Eşiğin günlere göre değişimi grafiği: 12 Ara'dan 20 Ara'ya her gün, o günün sonuna kadarki veriyle son model yeniden eğitilir; eşik ve B'nin o güne kadarki en düşük toprak değeri aynı grafikte çizilir (PNG, slayt için).
- Kartın elle konmuş kuralının (%25 / %40) B'nin NORMAL satırlarında verdiği alarmların tablosu: SULA ve YAKINDA_SULA sayıları (kartın gönderdiği `durum`'dan).
- Döngü 2'nin tamamını (ThingSpeak dahil, `data/islenmis/veri.csv`'den) gösteren toprak nemi grafiği; sulama, toparlanma, taşınma, ısıtıcı ve lamba olayları üstünde işaretli (PNG, slayt için).
- Sınırlamalar bölümü: tek kullanılabilir sarkma olayı, 4 günlük boşluk, taşınma ve toprak sensörünün yeniden takılması, ısıtıcı. Ağacın toprak eşiği %0 ile en düşük NORMAL değer arasındaki boşluğun ortasıdır, o aralıkta veri yok; test başarısı bu yüzden yüksek çıkar ve eşiğin doğruluğunu göstermez. Not olarak: 1 Ara 14:29'da toprak ~%7 iken bitki dikti, sarkma birkaç saat sonra geldi (eğitim verisi değil; sensör sonradan yeniden takıldı).

**Bitti sayılır**
- Özet tek komutla üretiliyor.

### T9 Web: tahmini kalan saat kartı

- [ ] Tamamlandı
- Hedef: sunumdan sonra (20 Aralık kararı)
- Branch: `web/kalan-saat`
- PR başlığı: `web: tahmini kalan saat karti`
- **Gerekli:** T7'nin JSON dosyası

**Yapılacaklar**
- Son ölçümden ve `regresyon.json`'daki SULA eşiği ve kalan saat penceresiyle tahmini kalan saat: pencerenin eğimi Supabase'deki ölçümlerden hesaplanır; pencerenin en az %75'i dolu değilse kalan saat gösterilmez
- Durum SULA ise kart "şimdi sula" gösterir
- Kalan saat 24'ün (`ESIK_YAKINDA_SAAT`) altına inince web YAKINDA SULA gösterir

**Bitti sayılır**
- Karttaki sayı, aynı girdilerle `regresyon.py`'nin verdiği sonuçla aynı.

### Vakit kalırsa (sırayla, kullanıcı isteyince)

- Web: fotoğraf kaydırıcısı (Supabase'deki kareler; tümü / gündüz / gece filtresi; `demo=true` ayrı). Gözlem formu yok, gözlemler CSV'de.
- `tools/timelapse.py`: SD kopyasından gündüz kareleriyle video (ffmpeg); `demo=true` ve günlükte geçersiz denen kareler hariç.
- ML: beyaz kağıt ve gündüz/gece ayarı (eski T3; Edanur'dan referans koordinatları gerekir).

Kesildi: tüm veriyi CSV indirme düğmesi (eski T10; `veri_indir.py` zaten CSV veriyor). Eski T4 grafikleri T2'ye katıldı.

---

## Edanur

### E1 Sensör kartı: kalibrasyon değerleri

- [x] Tamamlandı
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

- [x] Tamamlandı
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

- [x] Tamamlandı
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

- [x] Tamamlandı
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
- **Gerekli:** Tolga'dan kart için C başlık dosyası (T7: karar ağacı ve kalan saat hesabı): 19 Aralık prova, son hali 20 Aralık akşamı

**Yapılacaklar**
- Başlık dosyası (`ml/cikti/karar_modeli.h`) `include/`'a konur. `durumBelirle` SULA / NORMAL'i sadece ağaçtan (`agacSulaMi`) alır; `ESIK_SULA_YUZDE` ve `ESIK_YAKINDA_YUZDE` kuralları kalkar.
- Kartta YAKINDA_SULA ve 48 saatlik tampon yok; kalan saat ve YAKINDA SULA web'de (T9) görünür. Gönderilen `nem_egimi` 6 saat kalır.
- `durumBelirle`: eğim güncellenince `durum` yeniden hesaplanır (#3 incelemesi)
- `BLYNK_TOKEN` boşsa Blynk gönderimi atlanır (#2 incelemesi)

**Bitti sayılır**
- Yükleme kontrol listesi tamam; LED ve seri ekran ağaca göre doğru durumu gösteriyor.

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
  - **B parçası:** 11 Ara 21:54 – 17 Ara 21:55 (Supabase ve ThingSpeak). Günlükte ilk sarkma 12 Ara 00:45 (taşınmanın etkisi olabilir); etiket başlangıcı sayılmaz (15 Aralık).
  - 13 Ara 21:24'ten itibaren ısıtıcı kullanılıyor; açma/kapama saatleri günlükte.
  - 17 Ara 21:55'te bitki gece için mutfağa taşındı, toprak sensörünün kablosu ayrıktı; 18 Ara 10:33'te takıldı, değer ~15:00'te oturdu. 17 Ara 21:55 – 18 Ara 15:00 geçersiz.
  - **C parçası:** 18 Ara 15:00'ten sunuma kadar. İlk sarkma 18 Ara 11:20 (kamerada sarkma oranı 0,139 → 0,23). Sensör yeniden oturduğu için B ile aynı ölçekte olmayabilir.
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
- 15 Aralık (Tolga ve Edanur): SULAMA modelde yok. 5 Ara 14:51 – 6 Ara 08:40 (sulamadan toparlanmaya) dışlanır.
- 15 Aralık: `karar` etiketleri:
  - SULA: Döngü 1 kuru dönem, ThingSpeak 4 Ara 16:45–21:37 ve 5 Ara 11:45–14:51. B'de fotoğrafla doğrulanan yeni bir sarkma olursa ondan sonrası da SULA.
  - NORMAL: A (6 Ara 08:40 – 7 Ara 18:26) ve B (11 Ara 21:54 sonrası).
- 15 Aralık: 12 Ara 00:45 `ilk_sarkma` etiket başlangıcı sayılmaz (taşınma günü, toprak %26, fotoğrafta sarkma yok). Günlükten silinmez; `ml/ayar.json`'da gerekçesiyle dışlanır.
- 15 Aralık: YAKINDA_SULA sınıflandırıcının etiketi değil. T7'nin kalan saati (toprağın ağacın SULA eşiğine inmesine kalan süre) 24'ün altına inince YAKINDA_SULA (`ESIK_YAKINDA_SAAT` 24).
- 15 Aralık: Asıl karar modeli T8'deki karar ağacı. Girdiler `toprak_yuzde`, `nem_egimi`, `vpd_kpa`, `isik_yuzde`; `class_weight=balanced`. Eğitim: 4 Ara kuru parça ve A. Test: 5 Ara kuru parça ve B. Ağaç toprak dışında bir değişkenle bölüyorsa raporlanır. Kartın kuralıyla karşılaştırma ek tablo olarak durur.
- 15 Aralık: Ağaç ve kalan saat hesabı kart için C başlık dosyasına çevrilir. C çıktısının bilgisayarda sklearn ile tüm satırlarda aynı sonucu verdiği test edilir. Edanur'a teslim: 19 Aralık prova, son hali 20 Aralık akşamı.
- 15 Aralık: Değerlendirme zamana göre bölmeyle kalır (eğitim 4 Ara kuru ve A, test 5 Ara kuru ve B). Karta gidecek son model tüm etiketli veriyle (B dahil) yeniden eğitilir: 19 Aralık prova, son eğitim 20 Aralık akşamı (bitki 20'sinde sarkarsa kart güncel modelle gitmeli); C başlık dosyası, kalan saat ve web bu son modelin eşiğini kullanır. T8 raporunda iki modelin eşiği de yazılır.
- 15 Aralık: Kartta `durumBelirle` SULA / NORMAL'i ağaçtan, YAKINDA_SULA'yı kalan saatten alır. Kartın "toprak ≤ %40 ise YAKINDA_SULA" kuralı kalkar (E5; Edanur'un önerisiyle aynı).
- 15 Aralık: `nem_egimi` kartla aynı tanımla hesaplanır: son 6 saatteki ölçümlere en küçük kareler doğrusunun eğimi (%/saat); 1 saatten az veri varsa boş. Kart ölçüm sırasını kullanır; bilgisayar gerçek zamanları kullanır, veri boşluğunda arayı atlamaz. İki kuru parçanın ilk saatlerinde (öncesinde veri yok) eğim boştur; ağaç eksik değer desteğiyle eğitildiği için bu satırlar atılmaz.
- 15 Aralık: T7'nin toprak nemi tahmininde B zamana göre bölünür (ilk günler eğitim, son günler test) ve "değişmez" tahminiyle karşılaştırılır.
- 15 Aralık: B'de sunumdan önce sulanırsa, 5 Ara'daki gibi sulamadan `toparlandi` gözlemine kadar dışlanır; sonrası NORMAL.
- 15 Aralık: Ağaç eksik değer desteğiyle eğitilir, boş girdili satır atılmaz (A'da VPD 350/365 satırda boş; kartta da VPD ve açılıştan sonraki ilk saatte eğim boş gelebilir). Ağaç VPD'yi ya da `nem_egimi`'ni dönem farkını izleyecek şekilde kullanırsa raporlanır, o girdi çıkarılır ve yeniden eğitilir; karar toprağa dayanmalı. C başlık dosyası boş değerleri sklearn ile aynı dala gönderir, eşitlik testi boş girdili satırları da kapsar.
- 16 Aralık (Tolga ve Edanur, sunum): T11'e iki ek. (1) Eşiğin günlere göre değişimi: 12–20 Ara arasında her gün sonuna kadarki veriyle son model yeniden eğitilir; eşik ve B'nin o güne kadarki en düşük toprak değeri aynı grafikte. (2) Kartın elle konmuş kuralının (%25 / %40) B'nin NORMAL satırlarında verdiği SULA ve YAKINDA_SULA alarmlarının tablosu.
- 16 Aralık: T7'nin toprak nemi bölmesi: B'nin zamanca son %30'u test; eğitim, bölme anından 24 saat (ufuk) önce biter, böylece eğitim hedefleri test dönemine taşmaz. MAE tablosuna üçüncü yöntem olarak "eğim uzatma" (o anki `nem_egimi` × 24 saat) eklenir; kartın kalan saati bu yöntemle hesaplandığı için asıl sınanan budur.
- 16 Aralık: Eğim uzatma 6, 12, 24 ve 48 saatlik pencerelerle karşılaştırılır; testte en düşük MAE'yi veren pencere kalan saat için seçilir, `regresyon.json`'a ve `karar_modeli.h`'ye sabit olarak yazılır, web (T9) de bunu kullanır. Kalan saat ancak pencerenin en az %75'i dolu veriyle hesaplanır; kart yeniden başladıktan sonra bu süre dolana kadar kalan saat boş, YAKINDA_SULA çıkmaz. 16 Ara verisiyle seçilen pencere 48 saat (en az 36 saat veri).
- 16 Aralık: Edanur ısıtıcıya ek olarak lamba ya da fan deneyebilir. `veri_hazirla.py` günlükteki "Lamba açıldı/kapatıldı" ve "Fan açıldı/kapatıldı" notlarından `isitici` gibi `lamba` ve `fan` sütunları üretir. Bunlar şimdilik model girdisi değildir.
- 16 Aralık (Tolga'nın önerisi, Edanur onayladı): Kartta kalan saat tamponu yok (E5). Kart sunumda sadece ağaçla NORMAL / SULA gösterir; 15 Aralık'taki, kartın YAKINDA_SULA'yı kalan saatten alması kararı değişti. 48 saatlik tampon (5 dk'da bir 576 ölçüm, ~2,3 KB RTC belleği) sunumdan sonraya kalır. Kartın gönderdiği `nem_egimi` 6 saat olarak kalır. Kalan saat ve YAKINDA SULA sunumda web'de (T9) görünür.
- 20 Aralık: B 17 Ara 21:55'te biter (bitki taşındı, toprak sensörünün kablosu ayrık); 17 Ara 21:55 – 18 Ara 15:00 geçersiz. Yeni parça C: 18 Ara 15:00'ten sunuma kadar SULA (ilk sarkma 18 Ara 11:20). C, sensör yeniden oturduğu için B ile aynı ölçekte olmayabilir.
- 20 Aralık: Değerlendirme modeli aynı kalır (eğitim 4 Ara kuru ve A). Test iki ayrı tabloda raporlanır: (1) 5 Ara kuru ve B, (2) C. Son model C dahil tüm etiketli veriyle eğitilir. Toprak nemi regresyonu ve kalan saat penceresi yalnız B'de kalır.
- 20 Aralık: T9 (web kalan saat kartı) sunumdan sonraya alındı; 16 Aralık'taki "kalan saat ve YAKINDA SULA sunumda web'de görünür" kısmı buna göre değişti.

## Bekleyen kararlar

Bir karara ihtiyaç duyarsan tahmin etme, sor.

- **T420'nin yeri:** Isıtıcı açıkken WiFi sinyali -82 dBm'den -92/-96 dBm'e düştü. T420'nin, ev WiFi'sini kaybetmeden kartlara yaklaştırılması değerlendirilecek.
- Rapor teslim tarihi ve formatı (hocaya sorulacak)
