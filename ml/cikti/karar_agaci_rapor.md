# Karar ağacı raporu

Oluşturma: 2026-12-20T19:35:51+03:00. Veri: 2026-12-20T19:31:44+03:00'a kadar. sklearn 1.10.0, `DecisionTreeClassifier(max_depth=3, class_weight="balanced")`, eksik değerli satırlar dahil; kazancı sıfır bölmeler `min_impurity_decrease=1e-09` ile engellendi.

## Modeller

### Değerlendirme modeli (zamana göre bölme)

- Eğitim: 428 satır (A 365, kuru_4ara 63)
- Verilen girdiler: toprak_yuzde, nem_egimi, vpd_kpa, isik_yuzde; bölmede kullanılan: toprak_yuzde
- Toprak dışında bir girdiyle bölme yok.
- Sıfır kazanç koruması olmadan ağaç 3 düğüm; tahmin farkı 0 satır (ek düğümler kazancı sıfır bölmeler, iki kolu aynı sınıf).
- Toprak eşiği: **12.90** (`toprak_yuzde` <= eşik ise SULA)
- Eğitimde en yüksek SULA toprağı: 0.0, en düşük NORMAL toprağı: 25.8

### Son model (karta gidecek)

- Eğitim: 2811 satır (B 1723, C 624, A 365, kuru_4ara 63, kuru_5ara 36)
- Verilen girdiler: toprak_yuzde, nem_egimi, vpd_kpa, isik_yuzde; bölmede kullanılan: toprak_yuzde
- Toprak dışında bir girdiyle bölme yok.
- Sıfır kazanç koruması olmadan ağaç 5 düğüm; tahmin farkı 0 satır (ek düğümler kazancı sıfır bölmeler, iki kolu aynı sınıf).
- Toprak eşiği: **15.60** (`toprak_yuzde` <= eşik ise SULA)
- Eğitimde en yüksek SULA toprağı: 11.6, en düşük NORMAL toprağı: 19.6

## Test (değerlendirme modeli: 5 Ara kuru parça ve B)

Doğruluk: 1.000 (1759/1759)

| gerçek | SULA | NORMAL |
|---|---|---|
| SULA | 36 | 0 |
| NORMAL | 0 | 1723 |

| parca | doğru | satır |
|---|---|---|
| kuru_5ara | 36 | 36 |
| B | 1723 | 1723 |

## Ek test (değerlendirme modeli: C)

C 18 Ara 15:00'ten sonraki SULA satırlarıdır (ilk_sarkma 18 Ara 11:20). Toprak sensörü 18 Ara'da yeniden oturduğu için C'nin toprak yüzdeleri B ile aynı ölçekte olmayabilir; bu yüzden ayrı tabloda.

Doğruluk: 1.000 (624/624)

| gerçek | SULA | NORMAL |
|---|---|---|
| SULA | 624 | 0 |
| NORMAL | 0 | 0 |

## Kartın kuralıyla karşılaştırma (ek tablo)

Kartın gönderdiği `durum` ile `karar`, aynı satırlarda (2811 satır). Kartın kuralı ikiye indirilince (SULA / değil) etiketle aynı olan satır oranı: 0.572.

| parca | karar | NORMAL | YAKINDA_SULA | SULA |
|---|---|---|---|---|
| A | NORMAL | 0 | 365 | 0 |
| B | NORMAL | 0 | 519 | 1204 |
| C | SULA | 0 | 0 | 624 |
| kuru_4ara | SULA | 0 | 0 | 63 |
| kuru_5ara | SULA | 0 | 0 | 36 |

## B'nin gidişi

- Son ölçüm: 17.12 21:53, toprak %20.0
- Son 48 saatteki eğim: -0.0024 %/saat (-0.06 puan/gün, 576 ölçüm)
- Bu eğimle değerlendirme modeli eşiğine iniş: 18.04.2027 13:15 (~121.6 gün sonra)
- Bu eğimle son model eşiğine iniş: 03.03.2027 07:04 (~75.4 gün sonra)

## Notlar

- Değerlendirme modelinin toprak eşiği, eğitimdeki en yüksek SULA (%0.0) ile en düşük NORMAL (%25.8) toprak arasındaki boşluktadır; o aralıkta veri yok.
- Son modelinin toprak eşiği, eğitimdeki en yüksek SULA (%11.6) ile en düşük NORMAL (%19.6) toprak arasındaki boşluktadır; o aralıkta veri yok.
- Test başarısı bu yüzden yüksek çıkar, eşiğin doğruluğunu göstermez.
- Eşik yorumlanırken: günlükte 1 Ara 14:29'da toprak ~%7 iken bitki dikti, sarkma birkaç saat sonra geldi (eğitim verisi değil; sensör sonradan yeniden takıldı).
- Eğitimde sınıf ile dönem aynıdır (SULA yalnız kuru parçalarda, NORMAL yalnız A ve B'de); toprak dışı bir bölme bu yüzden dönem farkını izler ve girdi çıkarılır.
- Döngü 2'de kartın `durum`'u 5 dk önceki eğimle hesaplandı (`durumBelirle` gecikmesi, E5'te düzeltilecek). Kartın eşikleri dönem dönem değişti (E4 yüklemesi 7 Ara).
- Son model en son veriyle (B ve C dahil) yeniden eğitilir: 19 Aralık prova, son eğitim 20 Aralık akşamı; karta giden başlık dosyası 20 Aralık akşamki haldir (T7).
