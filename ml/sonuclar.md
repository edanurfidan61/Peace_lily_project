# Sonuç özeti

Üretim: 2026-12-20T19:47:01+03:00. Veri: 2026-12-20T19:31:44+03:00'a kadar. Komut: `python ml/sonuclar.py` (önce veri_indir, veri_hazirla, karar_agaci, regresyon).

## Veri envanteri

Kaynak başına (`tools/veri_envanteri.py` ile aynı hesap; boşluk: olağan aralığın 1,5 katından uzun ara):

| kaynak | kayıt | ilk | son | veri olan saat | 1 sa'ten uzun boşluk |
|---|---|---|---|---|---|
| thingspeak | 3291 | 04.12 16:46 | 20.12 19:31 | 277 / 388 | 3 (114,9 sa) |
| supabase_olcum | 2627 | 07.12 17:45 | 20.12 19:31 | 219 / 315 | 1 (97,5 sa) |
| supabase_foto | 1191 | 07.12 20:13 | 20.12 19:30 | 217 / 312 | 5 (99,9 sa) |
| sd_foto | 472 | 05.12 14:14 | 13.12 18:30 | 102 / 197 | 4 (99,8 sa) |

1 saatten uzun boşluklar:

- `thingspeak`: 04.12 21:37 → 05.12 11:45 (14,1 sa)
- `thingspeak`: 07.12 14:31 → 07.12 17:45 (3,2 sa)
- `thingspeak`: 07.12 18:26 → 11.12 19:56 (97,5 sa)
- `supabase_olcum`: 07.12 18:26 → 11.12 19:56 (97,5 sa)
- `supabase_foto`: 07.12 20:57 → 07.12 22:29 (1,5 sa)
- `supabase_foto`: 07.12 23:30 → 11.12 20:23 (92,9 sa)
- `supabase_foto`: 12.12 06:20 → 12.12 07:50 (1,5 sa)
- `supabase_foto`: 12.12 17:00 → 12.12 19:50 (2,8 sa)
- `supabase_foto`: 13.12 00:50 → 13.12 02:00 (1,2 sa)
- `sd_foto`: 07.12 17:00 → 07.12 21:01 (4,0 sa)
- `sd_foto`: 07.12 22:00 → 07.12 23:21 (1,4 sa)
- `sd_foto`: 07.12 23:30 → 11.12 20:23 (92,9 sa)
- `sd_foto`: 11.12 21:17 → 11.12 22:49 (1,5 sa)

Model için kullanılabilir (etiketli) veri, `data/islenmis/veri.csv`:

| parça | bölüm | karar | satır | etiketli saat | ilk | son |
|---|---|---|---|---|---|---|
| kuru_4ara | egitim | SULA | 63 | 6 | 04.12 16:46 | 04.12 21:37 |
| kuru_5ara | test | SULA | 36 | 4 | 05.12 11:45 | 05.12 14:46 |
| A | egitim | NORMAL | 365 | 33 | 06.12 08:41 | 07.12 18:26 |
| B | test | NORMAL | 1723 | 145 | 11.12 21:54 | 17.12 21:53 |
| C | ek_test | SULA | 624 | 53 | 18.12 15:00 | 20.12 19:31 |

Etiket dışı 212 satır (5 Ara 14:51 – 6 Ara 08:40, SULAMA modelde yok).

## Toprak nemi tahmini (T7), 24 saat ileri

B zamana göre bölündü: son %30 test, bölme anı 2026-12-15T10:18+03:00; eğitim bölmeden 24 saat önce biter. Testte yöntemler aynı satırlarda karşılaştırıldı. MAE puan (yüzde puanı).

| yöntem | eğitim MAE | eğitim satır | test MAE | test satır |
|---|---|---|---|---|
| regresyon | 0,686 | 707 | 1,002 | 429 |
| degismez | 1,172 | 707 | 0,775 | 429 |
| egim uzatma 6sa | 2,443 | 666 | 2,719 | 429 |
| egim uzatma 12sa | 2,228 | 612 | 2,298 | 429 |
| egim uzatma 24sa | 1,416 | 504 | 1,922 | 429 |
| egim uzatma 48sa | 0,496 | 288 | 1,718 | 429 |

Kalan saat penceresi: **48 saat** (eğim uzatmanın testte en düşük MAE'si; eğitimde de sıralama aynı), en az %75 dolu veriyle.

## Karar ağacı (T8)

| model | eğitim | toprak eşiği (SULA: ≤) | eğitimde en yüksek SULA | eğitimde en düşük NORMAL |
|---|---|---|---|---|
| değerlendirme | 4 Ara kuru + A (428 satır) | %12,90 | %0,0 | %25,8 |
| son (karta giden) | tüm etiketli: B, C, A, kuru_4ara, kuru_5ara (2811 satır) | %15,60 | %11,6 | %19,6 |

Değerlendirme modelinin testi iki ayrı tabloda.

Test 1: 5 Ara kuru + B (1759 satır), doğruluk 1,000:

| gerçek \ tahmin | SULA | NORMAL |
|---|---|---|
| SULA | 36 | 0 |
| NORMAL | 0 | 1723 |

Test 2: C (624 satır, hepsi SULA), doğruluk 1,000. C, 18 Ara 11:20 sarkmasından sonra toprak sensörü yeniden oturunca (18 Ara 15:00) başlar; B ile aynı ölçekte olmayabilir.

| gerçek \ tahmin | SULA | NORMAL |
|---|---|---|
| SULA | 624 | 0 |
| NORMAL | 0 | 0 |

## Eşiğin günlere göre değişimi

Her gün sonuna kadarki etiketli veriyle son model yeniden eğitildi. Eşik, o güne kadarki en yüksek SULA toprağı ile B'nin en düşük (NORMAL) toprağı arasındaki boşluğun ortasıdır. 17 Ara'ya kadar en yüksek SULA Döngü 1'in %0'ıdır; 18 Ara'dan itibaren C girer ve eşik yükselir (C'nin ölçeği için Sınırlamalar).

| gün sonu | ağacın eşiği | en yüksek SULA toprağı | B'nin en düşük toprağı (NORMAL) |
|---|---|---|---|
| 12.12 | %12,75 | %0,0 | %25,5 |
| 13.12 | %11,95 | %0,0 | %23,9 |
| 14.12 | %11,45 | %0,0 | %22,9 |
| 15.12 | %10,20 | %0,0 | %20,4 |
| 16.12 | %9,80 | %0,0 | %19,6 |
| 17.12 | %9,80 | %0,0 | %19,6 |
| 18.12 | %15,60 | %11,6 | %19,6 |
| 19.12 | %15,60 | %11,6 | %19,6 |
| 20.12 (gün bitmedi) | %15,60 | %11,6 | %19,6 |

![Eşiğin günlük değişimi](cikti/esik_gunluk.png)

## Kartın elle konmuş kuralının alarmları

B'nin NORMAL etiketli 1723 satırında kartın gönderdiği `durum` (kural: toprak ≤ %25 SULA, ≤ %40 ya da eğimle 24 saatten az kaldıysa YAKINDA_SULA):

| kartın durumu | satır | oran |
|---|---|---|
| NORMAL | 0 | %0,0 |
| YAKINDA_SULA | 519 | %30,1 |
| SULA | 1204 | %69,9 |

## Döngü 2'nin toprak nemi

![Döngü 2 toprak nemi](cikti/dongu2_toprak.png)

## Edge Impulse (fotoğraftan sarkma sınıfı)

Model MobileNetV1 96x96 0.25; 87 eğitim, 44 test karesi. Test günleri eğitimden ayrı (ardışık kareler aynı kümeye düşmesin diye): dik 17 Ara, hafif sarkmış 19 Ara sabah, solmuş 20 Ara. Kaynak: Edanur, 20 Aralık.

Test doğruluğu: **0,727** (32/44). Satır gerçek, sütun tahmin:

| gerçek \ tahmin | dik | hafif sarkmış | solmuş | doğru |
|---|---|---|---|---|
| dik | 8 | 4 | 0 | 8/12 |
| hafif sarkmış | 0 | 14 | 6 | 14/20 |
| solmuş | 2 | 0 | 10 | 10/12 |

- 2 solmuş kare dik sanıldı: sulanması gereken bitki dik görünüyor, en tehlikeli yöndeki hata.

## Sınırlamalar

- İki sarkma olayı var: Döngü 1 (sarkmadan önceki saatlerin verisi yok) ve 18 Ara 11:20 (C). 12 Ara 00:45 sarkması taşınma günü olduğu için etiket başlangıcı sayılmadı.
- Döngü 2'de 7 Ara 18:26 – 11 Ara 19:56 arası 4 günlük boşluk var (T420 interneti paylaşmadı).
- 11 Ara'da düzenek taşındı ve toprak sensörü yeniden takıldı: A ve B'nin toprak yüzdeleri aynı ölçekte değil.
- **Ölçek kırığı (17-18 Ara):** bitki 17 Ara 21:55'te mutfağa taşındı, toprak sensörünün kablosu ayrıktı; 18 Ara 10:33'te takıldı, değer %90'dan inerek ~15:00'te oturdu (17 Ara 21:55 – 18 Ara 15:00 dışlandı). Taşınmadan önce B %20,0, oturduktan sonra C %11,6 gösterdi; C'nin toprak yüzdeleri B ile aynı ölçekte olmayabilir. Son modelin eşiği (%15,60) C'nin en yüksek SULA (%11,6) ve B'nin en düşük NORMAL (%19,6) toprağı arasındaki boşluğun ortasıdır; bu boşluğun bir kısmı ölçek kırığından gelebilir. C değerlendirme modelinin testinde bu yüzden ayrı tabloda.
- 13 Ara'dan itibaren ısıtıcı, 16 Ara'da lamba da kullanıldı (açık saatleri günlükte); regresyonun eğitim döneminde ısıtıcı yalnız 14 ölçümde açıktı (13 Ara akşamı); katsayısı (1,56) bu az veriye dayanır. Toprak nemi tahmininde (yalnız B) regresyon "değişmez" tahminini geçemedi (test MAE 1,002 ve 0,775).
- Testte "değişmez" tahmini, kalan saatin yöntemi olan 48 saatlik eğim uzatmadan da iyi (test MAE 0,775 ve 1,718). B'nin test dönemi kayınca sıralama değişti: veri 16 Ara'ya kadarken (T7) 48 saatlik eğim uzatma test MAE 0,77 ile en iyiydi, şimdi "değişmez" en iyi. Bu veriyle hiçbir yöntem "değişmez"i tutarlı biçimde geçmiyor.
- Değerlendirme modelinin toprak eşiği (%12,90) en yüksek SULA (%0,0) ile en düşük NORMAL (%25,8) toprak arasındaki boşluğun ortasıdır; o aralıkta veri yok. Test başarısı bu yüzden yüksek çıkar ve eşiğin doğruluğunu göstermez.
- Not: günlükte 1 Ara 14:29'da toprak ~%7 iken bitki dikti, sarkma birkaç saat sonra geldi (eğitim verisi değil; sensör sonradan yeniden takıldı).
- Kalan saat penceresi (48 saat) B'nin testinde seçildi; eğitimde de sıralama aynı (48 saatin dolu olduğu 288 eğitim satırı).

