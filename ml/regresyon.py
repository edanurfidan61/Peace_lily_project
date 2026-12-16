"""Kalan saat (SULA eşiğine) ve toprak nemi tahmini (lineer regresyon).

Girdi:  data/islenmis/veri.csv (veri_hazirla.py), ml/cikti/karar_agaci.json (son model, karar_agaci.py),
        firmware/sensor_kart/include/config.h (ESIK_YAKINDA_SAAT)
Çıktı:  ml/cikti/regresyon.json        web için: SULA eşiği, kalan saat ayarları, regresyon katsayıları, MAE
        data/islenmis/kalan_saat.csv   her satır: ağaç, kalan saat, modelin durumu (0/1/2), kartın durumu

Kalan saat: son 6 saatlik nem eğimi son modelin SULA eşiğine kadar uzatılır (kalan_saat.py).
Modelin durumu: ağaç SULA derse 2; değilse kalan saat ESIK_YAKINDA_SAAT'in altındaysa 1; değilse 0.
Toprak nemi tahmini: B'de toprak_yuzde ufuk saat sonrası tahmin edilir. B zamana göre bölünür: son
--test-orani kadarı test; eğitim hedefleri test dönemine taşmasın diye eğitim, bölme anından ufuk kadar
önce biter. MAE (puan) üç yöntemle karşılaştırılır: regresyon, "değişmez" (toprak aynı kalır) ve
"eğim uzatma" (toprak + nem_egimi x ufuk; kartın kalan saati bu yöntemle hesaplanır).

Kullanım: python ml/regresyon.py [--ufuk 24] [--test-orani 0.3]
"""

import argparse
import json
import sys
from datetime import datetime, timedelta, timezone
from pathlib import Path

import numpy as np
import pandas as pd
from sklearn.linear_model import LinearRegression

from kalan_saat import EGIM_EN_AZ, agac_tahmin, config_degeri, son_model, sula_esigine_saat

KOK = Path(__file__).resolve().parent.parent
VERI = KOK / "data" / "islenmis" / "veri.csv"
KALAN_CSV = KOK / "data" / "islenmis" / "kalan_saat.csv"
CIKTI = Path(__file__).resolve().parent / "cikti" / "regresyon.json"
TR = timezone(timedelta(hours=3))
GIRDILER = ["toprak_yuzde", "nem_egimi", "vpd_kpa", "isik_yuzde", "isitici"]  # Alınan kararlar, 15 Aralık
HEDEF_TOLERANS = pd.Timedelta(minutes=10)  # ufuk sonrası ölçüm bu kadar yakınsa hedef sayılır


def kisa(t):
    return t.strftime("%d.%m %H:%M")


def mae(a, b):
    return float(np.mean(np.abs(np.asarray(a) - np.asarray(b))))


def main():
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    sys.stderr.reconfigure(encoding="utf-8", errors="replace")
    ap = argparse.ArgumentParser(description="Kalan saat ve toprak nemi regresyonu")
    ap.add_argument("--ufuk", type=float, default=24, help="kaç saat ileriyi tahmin (varsayılan 24)")
    ap.add_argument("--test-orani", type=float, default=0.3, help="B'nin zamanca son ne kadarı test (varsayılan 0.3)")
    a = ap.parse_args()
    ufuk = pd.Timedelta(hours=a.ufuk)

    v = pd.read_csv(VERI)
    v["zaman"] = pd.to_datetime(v["zaman"], utc=True, format="ISO8601").dt.tz_convert(TR)
    j, sm = son_model()
    esik = sm["sula_esigi_toprak_yuzde"]
    yakinda_saat = config_degeri("ESIK_YAKINDA_SAAT")

    # ---- Kalan saat ve modelin durumu (tüm satırlar) ----
    agac = agac_tahmin(sm["dugumler"], v[sm["girdiler"]].to_numpy(dtype=float), sm["girdiler"])
    kalan = sula_esigine_saat(v["toprak_yuzde"], v["nem_egimi"], esik)
    durum = np.where(agac == 1, 2, np.where(kalan < yakinda_saat, 1, 0))
    k = pd.DataFrame({
        "zaman": v["zaman"].map(lambda t: t.isoformat(timespec="seconds")),
        "toprak_yuzde": v["toprak_yuzde"], "nem_egimi": v["nem_egimi"],
        "agac_sula": agac, "sula_esigine_saat": np.round(kalan.astype(float), 2),
        "model_durum": durum, "kart_durum": v["durum"].astype("Int64"), "parca": v["parca"],
    })
    k.to_csv(KALAN_CSV, index=False, encoding="utf-8")

    son = v.iloc[-1]
    ad = {0: "NORMAL", 1: "YAKINDA_SULA", 2: "SULA"}
    ks = kalan[-1]
    print(f"SULA eşiği (son model): %{esik:.2f}; YAKINDA_SULA: kalan saat < {yakinda_saat:g} (config.h); "
          f"eğim < {EGIM_EN_AZ} %/sa değilse kalan saat yok")
    print(f"Son ölçüm {kisa(son['zaman'])}: toprak %{son['toprak_yuzde']:.1f}, eğim {son['nem_egimi']:.4f} %/sa -> "
          f"kalan saat {'yok' if np.isnan(ks) else f'{ks:.1f}'}, model {ad[int(durum[-1])]}, kart {ad.get(int(son['durum']), '?')}")
    b_mask = (v["parca"] == "B").to_numpy()
    print("B'de modelin durumu: " + ", ".join(f"{ad[d]} {int(((durum == d) & b_mask).sum())}" for d in (0, 1, 2)))

    # ---- Toprak nemi tahmini (B) ----
    b = v[(v["parca"] == "B") & v["karar"].notna()].sort_values("zaman").reset_index(drop=True)
    hedef = b[["zaman", "toprak_yuzde"]].rename(columns={"zaman": "hedef_zaman", "toprak_yuzde": "hedef"})
    b["hedef_zaman"] = b["zaman"] + ufuk
    d = pd.merge_asof(b.sort_values("hedef_zaman"), hedef, on="hedef_zaman", direction="nearest",
                      tolerance=HEDEF_TOLERANS).sort_values("zaman")
    hedefsiz = int(d["hedef"].isna().sum())
    eksik = int(d[GIRDILER].isna().any(axis=1).sum())
    d = d.dropna(subset=[*GIRDILER, "hedef"]).reset_index(drop=True)

    t0, t1 = d["zaman"].min(), d["zaman"].max()
    bolme = t0 + (t1 - t0) * (1 - a.test_orani)
    egitim = d[d["zaman"] + ufuk <= bolme]
    test = d[d["zaman"] > bolme]
    if len(egitim) < 10 or len(test) < 10:
        sys.exit(f"Eğitim ({len(egitim)}) ya da test ({len(test)}) çok az satır; --test-orani ya da --ufuk değiştir")

    lr = LinearRegression().fit(egitim[GIRDILER], egitim["hedef"])
    yontemler = {
        "regresyon": lambda x: lr.predict(x[GIRDILER]),
        "degismez": lambda x: x["toprak_yuzde"],
        # Kartın kalan saat yöntemi: o anki eğim ufuk boyunca sürer (eğitim gerekmez)
        "egim_uzatma": lambda x: x["toprak_yuzde"] + x["nem_egimi"] * a.ufuk,
    }
    tablo = pd.DataFrame({
        "egitim_mae": [mae(f(egitim), egitim["hedef"]) for f in yontemler.values()],
        "test_mae": [mae(f(test), test["hedef"]) for f in yontemler.values()],
    }, index=list(yontemler)).round(3)

    print(f"\nToprak nemi tahmini, {a.ufuk:g} saat ileri (B; hedefi olmayan {hedefsiz}, girdisi boş {eksik} satır atıldı)")
    print(f"  eğitim: {kisa(egitim['zaman'].min())} - {kisa(egitim['zaman'].max())}, {len(egitim)} satır")
    print(f"  test:   {kisa(test['zaman'].min())} - {kisa(test['zaman'].max())}, {len(test)} satır "
          f"(bölme {kisa(bolme)}; aradaki {a.ufuk:g} saat eğitime girmedi)")
    print("\n" + tablo.to_string())
    print("\nKatsayılar: " + ", ".join(f"{g} {c:+.4f}" for g, c in zip(GIRDILER, lr.coef_)) + f", sabit {lr.intercept_:+.3f}")

    sonuc = {
        "olusturma": datetime.now(TR).isoformat(timespec="seconds"),
        "veri_son": v["zaman"].max().isoformat(timespec="seconds"),
        "kalan_saat": {
            "sula_esigi_toprak_yuzde": esik,
            "esik_yakinda_saat": yakinda_saat,
            "egim_en_az": EGIM_EN_AZ,
            "aciklama": "nem_egimi < egim_en_az ve toprak > eşik ise kalan saat = (toprak - eşik) / -nem_egimi; "
                        "ağaç SULA değilse ve kalan saat < esik_yakinda_saat ise YAKINDA_SULA.",
            "agac_olusturma": j["olusturma"],
        },
        "toprak_tahmini": {
            "ufuk_saat": a.ufuk, "girdiler": GIRDILER,
            "katsayilar": dict(zip(GIRDILER, map(float, lr.coef_))), "sabit": float(lr.intercept_),
            "bolme": {"test_orani": a.test_orani, "bolme_ani": bolme.isoformat(timespec="minutes"),
                      "egitim_satir": len(egitim), "test_satir": len(test)},
            "mae": tablo.to_dict(orient="index"),
        },
    }
    CIKTI.write_text(json.dumps(sonuc, ensure_ascii=False, indent=2), encoding="utf-8")
    print(f"\nml/cikti/regresyon.json ve {KALAN_CSV.relative_to(KOK).as_posix()} yazıldı")


if __name__ == "__main__":
    main()
