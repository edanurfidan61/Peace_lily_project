/* ml/kart_basligi.py'nin C testi. stdin'den
 * "toprak_yuzde,nem_egimi,vpd_kpa,isik_yuzde,egim,dolu_saat" satırları okur (boş değer "nan");
 * her satır için "agacSulaMi,sulaEsigineSaat" yazar. egim ve dolu_saat kalan saat penceresinindir.
 * Derleme: cc -std=c99 -I ml/cikti -o kart_testi ml/kart_testi.c */
#include <stdio.h>
#include <stdlib.h>
#include "karar_modeli.h"

int main(void) {
  char satir[256];
  while (fgets(satir, sizeof satir, stdin)) {
    float x[6];
    char *p = satir;
    for (int i = 0; i < 6; i++) {
      x[i] = strtof(p, &p);
      if (*p == ',') p++;
    }
    printf("%d,%.9g\n", agacSulaMi(x[0], x[1], x[2], x[3]), (double)sulaEsigineSaat(x[0], x[4], x[5]));
  }
  return 0;
}
