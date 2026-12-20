# Karar ağacı raporu

Oluşturma: 2026-12-17T10:59:05+03:00. Veri: 2026-12-16T15:23:35+03:00'a kadar. sklearn 1.10.0, `DecisionTreeClassifier(max_depth=3, class_weight="balanced")`, eksik değerli satırlar dahil; kazancı sıfır bölmeler `min_impurity_decrease=1e-09` ile engellendi.

## Modeller

### Değerlendirme modeli (zamana göre bölme)

- Eğitim: 428 satır (A 365, kuru_4ara 63)
- Verilen girdiler: toprak_yuzde, nem_egimi, vpd_kpa, isik_yuzde; bölmede kullanılan: toprak_yuzde
- Toprak dışında bir girdiyle bölme yok.
- Sıfır kazanç koruması olmadan ağaç 3 düğüm; tahmin farkı 0 satır (ek düğümler kazancı sıfır bölmeler, iki kolu aynı sınıf).
- Toprak eşiği: **12.90** (`toprak_yuzde` <= eşik ise SULA)
- Eğitimde en yüksek SULA toprağı: 0.0, en düşük NORMAL toprağı: 25.8

### Son model (karta gidecek)

- Eğitim: 1821 satır (B 1357, A 365, kuru_4ara 63, kuru_5ara 36)
- Verilen girdiler: toprak_yuzde, nem_egimi, vpd_kpa, isik_yuzde; bölmede kullanılan: toprak_yuzde
- Toprak dışında bir girdiyle bölme yok.
- Sıfır kazanç koruması olmadan ağaç 3 düğüm; tahmin farkı 0 satır (ek düğümler kazancı sıfır bölmeler, iki kolu aynı sınıf).
- Toprak eşiği: **9.80** (`toprak_yuzde` <= eşik ise SULA)
- Eğitimde en yüksek SULA toprağı: 0.0, en düşük NORMAL toprağı: 19.6

## Test (değerlendirme modeli: 5 Ara kuru parça ve B)

Doğruluk: 1.000 (1393/1393)

| gerçek | SULA | NORMAL |
|---|---|---|
| SULA | 36 | 0 |
| NORMAL | 0 | 1357 |

| parca | doğru | satır |
|---|---|---|
| kuru_5ara | 36 | 36 |
| B | 1357 | 1357 |

## Kartın kuralıyla karşılaştırma (ek tablo)

Kartın gönderdiği `durum` ile `karar`, aynı satırlarda (1821 satır). Kartın kuralı ikiye indirilince (SULA / değil) etiketle aynı olan satır oranı: 0.539.

| parca | karar | NORMAL | YAKINDA_SULA | SULA |
|---|---|---|---|---|
| A | NORMAL | 0 | 365 | 0 |
| B | NORMAL | 0 | 518 | 839 |
| kuru_4ara | SULA | 0 | 0 | 63 |
| kuru_5ara | SULA | 0 | 0 | 36 |

## B'nin gidişi

- Son ölçüm: 16.12 15:23, toprak %20.2
- Son 48 saatteki eğim: -0.0850 %/saat (-2.04 puan/gün, 577 ölçüm)
- Bu eğimle değerlendirme modeli eşiğine iniş: 20.12.2026 05:17 (~3.6 gün sonra)
- Bu eğimle son model eşiğine iniş: 21.12.2026 17:45 (~5.1 gün sonra)

## Notlar

- Toprak eşiği %0 ile en düşük NORMAL değer arasındaki boşluğun ortasıdır; o aralıkta veri yok. Test başarısı bu yüzden yüksek çıkar, eşiğin doğruluğunu göstermez.
- Eşik yorumlanırken: günlükte 1 Ara 14:29'da toprak ~%7 iken bitki dikti, sarkma birkaç saat sonra geldi (eğitim verisi değil; sensör sonradan yeniden takıldı).
- Eğitimde sınıf ile dönem aynıdır (SULA yalnız kuru parçalarda, NORMAL yalnız A ve B'de); toprak dışı bir bölme bu yüzden dönem farkını izler ve girdi çıkarılır.
- Döngü 2'de kartın `durum`'u 5 dk önceki eğimle hesaplandı (`durumBelirle` gecikmesi, E5'te düzeltilecek). Kartın eşikleri dönem dönem değişti (E4 yüklemesi 7 Ara).
- Son model en son veriyle (B dahil) yeniden eğitilir: 19 Aralık prova, son eğitim 20 Aralık akşamı; karta giden başlık dosyası 20 Aralık akşamki haldir (T7).
