"""Kalan saat ve karar ağacı: bilgisayar tarafı. Kartın başlık dosyasıyla (ml/cikti/karar_modeli.h)
aynı hesabı yapar; regresyon.py ve kart_basligi.py kullanır.

sula_esigine_saat: kartın durumBelirle'sindeki sulaEsigineSaat ile aynı biçim, float32'de:
  eğim < EGIM_EN_AZ ve toprak > SULA eşiği ise (toprak - eşik) / -eğim; değilse boş.
agac_tahmin: karar_agaci.json'daki ağaçla tahmin; boş girdi sklearn'ün eksik değer yönüne gider.
"""

import json
import re
from pathlib import Path

import numpy as np

KOK = Path(__file__).resolve().parent.parent
CONFIG = KOK / "firmware" / "sensor_kart" / "include" / "config.h"
AGAC_JSON = KOK / "ml" / "cikti" / "karar_agaci.json"

# Kartın durumBelirle'sindeki eğim sınırı (%/saat; src/main.cpp, config.h'de değil). Toprak bundan
# yavaş kuruyorsa kalan saat hesaplanmaz.
EGIM_EN_AZ = -0.01


def config_degeri(ad):
    """Sensör kartının config.h'sindeki bir #define değeri (eşikler sadece orada durur)."""
    m = re.search(rf"^\s*#define\s+{ad}\s+(-?[0-9.]+)", CONFIG.read_text(encoding="utf-8"), re.M)
    if not m:
        raise SystemExit(f"config.h'de {ad} yok")
    return float(m.group(1))


def son_model():
    """karar_agaci.json ve içindeki son model (karta gidecek ağaç)."""
    j = json.loads(AGAC_JSON.read_text(encoding="utf-8"))
    m = j["son_model"]
    if m["sula_esigi_toprak_yuzde"] is None:
        raise SystemExit("Son modelin SULA eşiği belirsiz (birden fazla toprak bölmesi); kullanıcıya sor.")
    return j, m


def sula_esigine_saat(toprak, egim, esik):
    """SULA eşiğine kalan saat (float32, kart gibi). Boş girdi, yavaş kuruma ya da eşiğin altı: boş."""
    t = np.asarray(toprak, dtype=np.float32)
    e = np.asarray(egim, dtype=np.float32)
    # Eşik karşılaştırması ağaçla aynı: float32 değer, float64 eşikle. NaN karşılaştırmaları False.
    kosul = (e < np.float32(EGIM_EN_AZ)) & (t.astype(np.float64) > esik)
    with np.errstate(invalid="ignore", divide="ignore"):
        k = (t - np.float32(esik)) / -e
    return np.where(kosul, k, np.float32(np.nan)).astype(np.float32)


def agac_tahmin(dugumler, X, girdiler):
    """JSON'daki ağaçla tahmin: 1 SULA, 0 NORMAL. X: girdiler sırasında float32 dizi (satır x girdi)."""
    d = {n["dugum"]: n for n in dugumler}
    X = np.asarray(X, dtype=np.float32)
    sonuc = np.empty(len(X), dtype=np.int8)
    for i, satir in enumerate(X):
        n = d[0]
        while "girdi" in n:
            x = satir[girdiler.index(n["girdi"])]
            sola = n["bos_sola"] if np.isnan(x) else float(x) <= n["esik"]
            n = d[n["sol"] if sola else n["sag"]]
        sonuc[i] = 1 if n["sinif"] == "SULA" else 0
    return sonuc
