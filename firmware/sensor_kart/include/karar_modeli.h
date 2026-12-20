/* karar_modeli.h: OTOMATIK URETILDI (python ml/kart_basligi.py). Elle degistirme, yeniden uret.
 * Karar agaci: son model (tum etiketli veri; IMPLEMENTATION_PLAN.md T7, T8). Veri 2026-12-20T19:31:44+03:00'a kadar,
 * agac 2026-12-20T19:35:51+03:00, sklearn 1.10.0.
 *
 * Kullanim (E5, durumBelirle): kart sadece agacSulaMi'yi kullanir; 1 ise SULA, 0 ise NORMAL.
 * agacSulaMi'nin nem_egimi'si kartin 6 saatlik nem_egimi'sidir.
 * Kartta YAKINDA_SULA ve kalan saat tamponu yok (IMPLEMENTATION_PLAN.md > Alinan kararlar, 16 Aralik);
 * YAKINDA_SULA ve kalan saat web'de hesaplanir (T9).
 * sulaEsigineSaat web'in kalan saat hesabinin C halidir; kart bugun cagirmaz, sonraki kullanim icindir.
 * egim'i son KARAR_EGIM_PENCERE_SAAT saatin en kucuk kareler egimidir (%/saat); dolu_saat, bu egimin
 * hesaplandigi olcumlerin kapsadigi suredir. dolu_saat KARAR_EGIM_EN_AZ_DOLULUK x KARAR_EGIM_PENCERE_SAAT'ten
 * azsa kalan saat NAN'dir.
 * Bos (NAN) girdi sklearn'un eksik deger yonune gider. Esik karsilastirmasi double'da (sklearn gibi).
 */
#ifndef KARAR_MODELI_H
#define KARAR_MODELI_H

#include <math.h>

#define KARAR_SULA_ESIGI 15.600000381469727  /* toprak_yuzde <= esik: SULA (%) */
#define KARAR_EGIM_EN_AZ (-0.01f)  /* %/saat; bundan yavas kurumada kalan saat yok */
#define KARAR_EGIM_PENCERE_SAAT 48.0f  /* kalan saat egimi; testte en dusuk MAE (regresyon.py) */
#define KARAR_EGIM_EN_AZ_DOLULUK 0.75f  /* pencerenin en az bu kadari dolu olmali */

/* 1: SULA, 0: NORMAL. */
static inline int agacSulaMi(float toprak_yuzde, float nem_egimi, float vpd_kpa, float isik_yuzde) {
  (void)nem_egimi;
  (void)vpd_kpa;
  (void)isik_yuzde;
  if (isnan(toprak_yuzde) ? 0 : ((double)toprak_yuzde <= 15.600000381469727)) {  /* dugum 0; bos deger saga */
    return 1;  /* dugum 1: SULA */
  } else {
    return 0;  /* dugum 2: NORMAL */
  }
}

/* SULA esigine kalan saat. Pencere yeterince dolu degilse, egim bos ya da KARAR_EGIM_EN_AZ'dan yavassa,
 * toprak bos ya da esigin altindaysa NAN. */
static inline float sulaEsigineSaat(float toprak_yuzde, float egim, float dolu_saat) {
  if (!(dolu_saat >= KARAR_EGIM_EN_AZ_DOLULUK * KARAR_EGIM_PENCERE_SAAT)) return NAN;
  if (!(egim < KARAR_EGIM_EN_AZ)) return NAN;
  if (!((double)toprak_yuzde > KARAR_SULA_ESIGI)) return NAN;
  return (toprak_yuzde - (float)KARAR_SULA_ESIGI) / -egim;
}

#endif
