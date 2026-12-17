# Sonuç özeti

Üretim: 2026-12-17T10:59:59+03:00. Veri: 2026-12-16T15:23:35+03:00'a kadar. Komut: `python ml/sonuclar.py` (önce veri_indir, veri_hazirla, karar_agaci, regresyon).

## Veri envanteri

Kaynak başına (`tools/veri_envanteri.py` ile aynı hesap; boşluk: olağan aralığın 1,5 katından uzun ara):

| kaynak | kayıt | ilk | son | veri olan saat | 1 sa'ten uzun boşluk |
|---|---|---|---|---|---|
| thingspeak | 2067 | 04.12 16:46 | 16.12 15:23 | 177 / 288 | 3 (114,9 sa) |
| supabase_olcum | 1403 | 07.12 17:45 | 16.12 15:23 | 119 / 215 | 1 (97,5 sa) |
| supabase_foto | 600 | 07.12 20:13 | 16.12 15:20 | 117 / 212 | 5 (99,9 sa) |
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
| B | test | NORMAL | 1357 | 115 | 11.12 21:54 | 16.12 15:23 |

Etiket dışı 212 satır (5 Ara 14:51 – 6 Ara 08:40, SULAMA modelde yok).

## Toprak nemi tahmini (T7), 24 saat ileri

B zamana göre bölündü: son %30 test, bölme anı 2026-12-14T12:57+03:00; eğitim bölmeden 24 saat önce biter. Testte yöntemler aynı satırlarda karşılaştırıldı. MAE puan (yüzde puanı).

| yöntem | eğitim MAE | eğitim satır | test MAE | test satır |
|---|---|---|---|---|
| regresyon | 0,623 | 451 | 1,758 | 319 |
| degismez | 1,291 | 451 | 1,902 | 319 |
| egim uzatma 6sa | 2,704 | 410 | 4,540 | 319 |
| egim uzatma 12sa | 2,679 | 356 | 3,290 | 319 |
| egim uzatma 24sa | 1,655 | 248 | 2,284 | 319 |
| egim uzatma 48sa | 0,435 | 32 | 0,769 | 319 |

Kalan saat penceresi: **48 saat** (eğim uzatmanın testte en düşük MAE'si; eğitimde de sıralama aynı), en az %75 dolu veriyle.

## Karar ağacı (T8)

| model | eğitim | toprak eşiği (SULA: ≤) | eğitimde en düşük NORMAL |
|---|---|---|---|
| değerlendirme | 4 Ara kuru + A (428 satır) | %12,90 | %25,8 |
| son (karta giden) | tüm etiketli (1821 satır) | %9,80 | %19,6 |

Test (5 Ara kuru + B, 1393 satır), doğruluk 1,000:

| gerçek \ tahmin | SULA | NORMAL |
|---|---|---|
| SULA | 36 | 0 |
| NORMAL | 0 | 1357 |

## Eşiğin günlere göre değişimi

Her gün sonuna kadarki etiketli veriyle son model yeniden eğitildi. Eşik, %0 ile B'nin o güne kadarki en düşük toprağı arasındaki boşluğun ortasıdır.

| gün sonu | ağacın eşiği | B'nin en düşük toprağı |
|---|---|---|
| 12.12 | %12,75 | %25,5 |
| 13.12 | %11,95 | %23,9 |
| 14.12 | %11,45 | %22,9 |
| 15.12 | %10,20 | %20,4 |
| 16.12 (gün bitmedi) | %9,80 | %19,6 |

![Eşiğin günlük değişimi](cikti/esik_gunluk.png)

## Kartın elle konmuş kuralının alarmları

B'nin NORMAL etiketli 1357 satırında kartın gönderdiği `durum` (kural: toprak ≤ %25 SULA, ≤ %40 ya da eğimle 24 saatten az kaldıysa YAKINDA_SULA):

| kartın durumu | satır | oran |
|---|---|---|
| NORMAL | 0 | %0,0 |
| YAKINDA_SULA | 518 | %38,2 |
| SULA | 839 | %61,8 |

## Döngü 2'nin toprak nemi

![Döngü 2 toprak nemi](cikti/dongu2_toprak.png)

## Edge Impulse

Bekleniyor: Edanur'un cevabına göre bu bölüm dolacak ya da çıkacak (değer gelirse `python ml/sonuclar.py --edge-impulse 0.87` gibi verilir).

## Sınırlamalar

- Kullanılabilir tek sarkma olayı var (Döngü 1); sarkmadan önceki saatlerin verisi yok. 12 Ara 00:45 sarkması taşınma günü olduğu için etiket başlangıcı sayılmadı.
- Döngü 2'de 7 Ara 18:26 – 11 Ara 19:56 arası 4 günlük boşluk var (T420 interneti paylaşmadı).
- 11 Ara'da düzenek taşındı ve toprak sensörü yeniden takıldı: A ve B'nin toprak yüzdeleri aynı ölçekte değil.
- 13 Ara'dan itibaren ısıtıcı, 16 Ara'da lamba da kullanıldı (açık saatleri günlükte). Regresyonun eğitim döneminde ısıtıcı hiç açık değildi; regresyon "değişmez" tahminini az farkla geçti (test MAE 1,758 ve 1,902), ama ısıtıcının etkisini öğrenemedi (katsayısı 0).
- Ağacın toprak eşiği %0 ile en düşük NORMAL değer arasındaki boşluğun ortasıdır; o aralıkta veri yok. Test başarısı bu yüzden yüksek çıkar ve eşiğin doğruluğunu göstermez. Son modelin eşiği B kurudukça iner (grafik).
- Not: günlükte 1 Ara 14:29'da toprak ~%7 iken bitki dikti, sarkma birkaç saat sonra geldi (eğitim verisi değil; sensör sonradan yeniden takıldı).
- Kalan saat penceresi (48 saat) test üzerinde seçildi; eğitimde de sıralama aynı, ama eğitimde 48 saatin dolu olduğu satır az.

