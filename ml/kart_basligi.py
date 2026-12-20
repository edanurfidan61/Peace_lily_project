"""Kart için C başlık dosyası: son karar ağacı ve SULA eşiğine kalan saat.

Girdi:  ml/cikti/karar_agaci.json (karar_agaci.py), ml/cikti/regresyon.json (kalan saat penceresi;
        regresyon.py), data/islenmis/veri.csv
Çıktı:  ml/cikti/karar_modeli.h  (Edanur firmware/sensor_kart/include/'a koyar; E5)
Sıra: karar_agaci.py, regresyon.py, kart_basligi.py

Test, tüm satırlarda (boş girdili satırlar dahil):
  1. JSON'daki ağaç (kalan_saat.agac_tahmin) ile sklearn'ün son modeli aynı tahmini veriyor
     (son model aynı veriyle karar_agaci.egit ile yeniden eğitilir).
  2. Başlık dosyası C'de derlenir (ml/kart_testi.c); ağaç sklearn'le, kalan saat Python'la aynı.
Derleyici: CC ortam değişkeni; yoksa "python -m ziglang cc" (ziglang paketi kuruluysa).

Kullanım: python ml/kart_basligi.py
"""

import importlib.util
import os
import shlex
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np
import pandas as pd

from kalan_saat import (EGIM_EN_AZ, EN_AZ_DOLULUK, agac_tahmin, kalan_saat_ayari, pencere_egimi, son_model,
                        sula_esigine_saat)
from karar_agaci import GIRDILER, TR, VERI, egit

ML = Path(__file__).resolve().parent
BASLIK = ML / "cikti" / "karar_modeli.h"
TEST_C = ML / "kart_testi.c"


def agac_kodu(d, n, girinti):
    g = "  " * girinti
    dg = d[n]
    if "girdi" not in dg:
        return f"{g}return {1 if dg['sinif'] == 'SULA' else 0};  /* dugum {n}: {dg['sinif']} */\n"
    x, bos = dg["girdi"], 1 if dg["bos_sola"] else 0
    return (f"{g}if (isnan({x}) ? {bos} : ((double){x} <= {dg['esik']!r})) {{  /* dugum {n}; bos deger "
            f"{'sola' if bos else 'saga'} */\n"
            + agac_kodu(d, dg["sol"], girinti + 1) + f"{g}}} else {{\n"
            + agac_kodu(d, dg["sag"], girinti + 1) + f"{g}}}\n")


def baslik_yaz(j, sm, ks):
    d = {n["dugum"]: n for n in sm["dugumler"]}
    kullanilan = {n["girdi"] for n in sm["dugumler"] if "girdi" in n}
    void = "".join(f"  (void){g};\n" for g in GIRDILER if g not in kullanilan)
    imza = ", ".join(f"float {g}" for g in GIRDILER)
    metin = f"""/* karar_modeli.h: OTOMATIK URETILDI (python ml/kart_basligi.py). Elle degistirme, yeniden uret.
 * Karar agaci: son model (tum etiketli veri; IMPLEMENTATION_PLAN.md T7, T8). Veri {j['veri_son']}'a kadar,
 * agac {j['olusturma']}, sklearn {j['sklearn']}.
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

#define KARAR_SULA_ESIGI {sm['sula_esigi_toprak_yuzde']!r}  /* toprak_yuzde <= esik: SULA (%) */
#define KARAR_EGIM_EN_AZ ({EGIM_EN_AZ}f)  /* %/saat; bundan yavas kurumada kalan saat yok */
#define KARAR_EGIM_PENCERE_SAAT {float(ks['pencere_saat'])!r}f  /* kalan saat egimi; testte en dusuk MAE (regresyon.py) */
#define KARAR_EGIM_EN_AZ_DOLULUK {float(ks['en_az_doluluk'])!r}f  /* pencerenin en az bu kadari dolu olmali */

/* 1: SULA, 0: NORMAL. */
static inline int agacSulaMi({imza}) {{
{void}{agac_kodu(d, 0, 1)}}}

/* SULA esigine kalan saat. Pencere yeterince dolu degilse, egim bos ya da KARAR_EGIM_EN_AZ'dan yavassa,
 * toprak bos ya da esigin altindaysa NAN. */
static inline float sulaEsigineSaat(float toprak_yuzde, float egim, float dolu_saat) {{
  if (!(dolu_saat >= KARAR_EGIM_EN_AZ_DOLULUK * KARAR_EGIM_PENCERE_SAAT)) return NAN;
  if (!(egim < KARAR_EGIM_EN_AZ)) return NAN;
  if (!((double)toprak_yuzde > KARAR_SULA_ESIGI)) return NAN;
  return (toprak_yuzde - (float)KARAR_SULA_ESIGI) / -egim;
}}

#endif
"""
    BASLIK.write_text(metin, encoding="utf-8", newline="\n")


def derleyici():
    if os.environ.get("CC"):
        return shlex.split(os.environ["CC"])
    if importlib.util.find_spec("ziglang"):
        return [sys.executable, "-m", "ziglang", "cc"]
    return None


def sayi(x):
    return "nan" if np.isnan(x) else repr(float(x))


def main():
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    sys.stderr.reconfigure(encoding="utf-8", errors="replace")
    j, sm = son_model()
    ks = kalan_saat_ayari()
    esik, pencere = sm["sula_esigi_toprak_yuzde"], ks["pencere_saat"]
    if ks["sula_esigi_toprak_yuzde"] != esik:
        sys.exit("regresyon.json eski ağacın eşiğiyle yazılmış: önce python ml/regresyon.py")
    baslik_yaz(j, sm, ks)
    print(f"{BASLIK.relative_to(ML.parent).as_posix()} yazıldı: SULA eşiği {esik!r}, {len(sm['dugumler'])} düğüm, "
          f"eğim sınırı {EGIM_EN_AZ}, kalan saat penceresi {pencere} sa (en az %{EN_AZ_DOLULUK * 100:.0f} dolu)")

    v = pd.read_csv(VERI)
    v["zaman"] = pd.to_datetime(v["zaman"], utc=True, format="ISO8601").dt.tz_convert(TR)
    # Sütunlar: ağacın 4 girdisi, kalan saat penceresinin eğimi, dolu süre
    egim_p, dolu = pencere_egimi(v["zaman"], v["toprak_yuzde"], pencere, ks["olcum_araligi_dk"] / 60)
    X = np.column_stack([v[GIRDILER].to_numpy(dtype=float), egim_p, dolu]).astype(np.float32)
    # Gerçek veride eşiğe yakın toprak yok: sınırlar yapay satırlarla da denenir (eşiğin tam kendisi,
    # bir float altı / üstü; eğim sınırı ve komşuları; doluluk sınırı ve bir float altı; boş değerler)
    e32, g32 = np.float32(esik), np.float32(EGIM_EN_AZ)
    d32 = np.float32(EN_AZ_DOLULUK) * np.float32(pencere)
    yon = (np.float32(-np.inf), np.float32(np.inf))
    topraklar = [e32, *(np.nextafter(e32, y) for y in yon), 0, 100, np.nan, e32 + 0.5]
    egimler = [g32, *(np.nextafter(g32, y) for y in yon), -1, 0, 0.5, np.nan]
    dolular = [d32, np.nextafter(d32, yon[0]), 0, pencere]
    yapay = np.array([[t, g, vpd, isik, g, dl] for t in topraklar for g in egimler for dl in dolular
                      for vpd in (np.nan, 0.8) for isik in (np.nan, 50)], dtype=np.float32)
    X = np.vstack([X, yapay])
    bos = int(np.isnan(X).any(axis=1).sum())

    # 1. JSON'daki ağaç = sklearn'ün son modeli
    e = v[v["karar"].notna()]
    sk = egit(e, "Son model")
    if sk["esik"] != esik:
        sys.exit(f"JSON'daki eşik ({esik}) yeniden eğitilen modelle ({sk['esik']}) aynı değil: "
                 "veri değişmiş, önce python ml/karar_agaci.py")
    Xdf = pd.DataFrame(X[:, :4].astype(float), columns=GIRDILER)
    sk_sula = (sk["model"].predict(Xdf[sk["girdiler"]]) == "SULA").astype(np.int8)
    py_sula = agac_tahmin(sm["dugumler"], X[:, :4], GIRDILER)
    fark = int((sk_sula != py_sula).sum())
    print(f"Test 1, JSON ağacı ve sklearn: {len(v)} veri + {len(yapay)} yapay sınır satırı "
          f"({bos} satırda boş girdi), fark {fark}")
    if fark:
        sys.exit("Test 1 başarısız")

    # 2. C: başlık dosyası derlenir, ağaç ve kalan saat karşılaştırılır
    py_kalan = sula_esigine_saat(X[:, 0], X[:, 4], X[:, 5], esik, pencere)
    cc = derleyici()
    if cc is None:
        sys.exit("Test 2 yapılmadı: C derleyicisi yok (CC ortam değişkeni ya da pip install ziglang)")
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "kart_testi.exe"
        sonuc = subprocess.run([*cc, "-std=c99", "-O2", "-Wall", "-I", str(BASLIK.parent), "-o", str(exe), str(TEST_C)],
                               capture_output=True, text=True)
        if sonuc.returncode != 0:
            sys.exit(f"Derleme başarısız:\n{sonuc.stderr}")
        if sonuc.stderr.strip():
            print(f"Derleyici uyarıları:\n{sonuc.stderr.strip()}")
        girdi = "".join(",".join(sayi(x) for x in satir) + "\n" for satir in X)
        cikti = subprocess.run([str(exe)], input=girdi, capture_output=True, text=True, check=True).stdout
    c = np.array([s.split(",") for s in cikti.strip().splitlines()])
    c_sula = c[:, 0].astype(np.int8)
    c_kalan = c[:, 1].astype(float).astype(np.float32)
    agac_fark = int((c_sula != sk_sula).sum())
    ikisi_bos = np.isnan(c_kalan) & np.isnan(py_kalan)
    kalan_fark = int((~ikisi_bos & (c_kalan != py_kalan)).sum())
    print(f"Test 2, C ve sklearn/Python: {len(c)} satır; ağaç farkı {agac_fark}, kalan saat farkı {kalan_fark} "
          f"(kalan saat dolu {int((~np.isnan(py_kalan)).sum())} satır)")
    if len(c) != len(X) or agac_fark or kalan_fark:
        sys.exit("Test 2 başarısız")
    print("Başlık dosyası testi geçti.")


if __name__ == "__main__":
    main()
