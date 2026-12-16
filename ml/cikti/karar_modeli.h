/* karar_modeli.h: OTOMATIK URETILDI (python ml/kart_basligi.py). Elle degistirme, yeniden uret.
 * Karar agaci: son model (tum etiketli veri; IMPLEMENTATION_PLAN.md T7, T8). Veri 2026-12-16T15:23:35+03:00'a kadar,
 * agac 2026-12-16T15:28:29+03:00, sklearn 1.10.0.
 *
 * Kullanim (E5, durumBelirle):
 *   agacSulaMi(...) 1 ise SULA;
 *   degilse sulaEsigineSaat(toprak, egim) < ESIK_YAKINDA_SAAT (config.h) ise YAKINDA_SULA; degilse NORMAL.
 * Bos (NAN) girdi sklearn'un eksik deger yonune gider. Esik karsilastirmasi double'da (sklearn gibi).
 */
#ifndef KARAR_MODELI_H
#define KARAR_MODELI_H

#include <math.h>

#define KARAR_SULA_ESIGI 9.800000190734863  /* toprak_yuzde <= esik: SULA (%) */
#define KARAR_EGIM_EN_AZ (-0.01f)  /* %/saat; kartin durumBelirle'sindeki sinir */

/* 1: SULA, 0: NORMAL. */
static inline int agacSulaMi(float toprak_yuzde, float nem_egimi, float vpd_kpa, float isik_yuzde) {
  (void)nem_egimi;
  (void)vpd_kpa;
  (void)isik_yuzde;
  if (isnan(toprak_yuzde) ? 0 : ((double)toprak_yuzde <= 9.800000190734863)) {  /* dugum 0; bos deger saga */
    return 1;  /* dugum 1: SULA */
  } else {
    return 0;  /* dugum 2: NORMAL */
  }
}

/* SULA esigine kalan saat. Egim bos ya da KARAR_EGIM_EN_AZ'dan yavas, toprak bos ya da esigin altindaysa NAN. */
static inline float sulaEsigineSaat(float toprak_yuzde, float nem_egimi) {
  if (!(nem_egimi < KARAR_EGIM_EN_AZ)) return NAN;
  if (!((double)toprak_yuzde > KARAR_SULA_ESIGI)) return NAN;
  return (toprak_yuzde - (float)KARAR_SULA_ESIGI) / -nem_egimi;
}

#endif
