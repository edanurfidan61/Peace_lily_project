"""Kalan saat (SULA eşiğine) ve toprak nemi tahmini (lineer regresyon).

Girdi:  data/islenmis/veri.csv (veri_hazirla.py), ml/cikti/karar_agaci.json (son model, karar_agaci.py),
        firmware/sensor_kart/include/config.h (ESIK_YAKINDA_SAAT)
Çıktı:  ml/cikti/regresyon.json        web ve kart başlığı için: SULA eşiği, kalan saat penceresi ve
                                       doluluğu, regresyon katsayıları, MAE
        data/islenmis/kalan_saat.csv   her satır: ağaç, kalan saat, modelin durumu (0/1/2), kartın durumu

Toprak nemi tahmini: B'de toprak_yuzde ufuk saat sonrası tahmin edilir. B zamana göre bölünür: son
--test-orani kadarı test; eğitim hedefleri test dönemine taşmasın diye eğitim, bölme anından ufuk kadar
önce biter. MAE (puan) karşılaştırılır: regresyon, "değişmez" (toprak aynı kalır) ve "eğim uzatma"
(toprak + eğim x ufuk) 6, 12, 24, 48 saatlik eğim pencereleriyle. Eğim, pencerenin en az %75'i dolu
değilse hesaplanmaz. Yöntemler testte aynı satırlarda (dört pencerenin de dolu olduğu) karşılaştırılır.
Kalan saat penceresi: testte MAE'si en düşük eğim uzatma penceresi; regresyon.json'a yazılır, karar_modeli.h
ve web (T9) bunu kullanır.
Kalan saat: o pencerenin eğimi son modelin SULA eşiğine kadar uzatılır (kalan_saat.py). Modelin durumu:
ağaç SULA derse 2; değilse kalan saat ESIK_YAKINDA_SAAT'in altındaysa 1; değilse 0.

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

from kalan_saat import (EGIM_EN_AZ, EN_AZ_DOLULUK, agac_tahmin, config_degeri, pencere_egimi, son_model,
                        sula_esigine_saat)

KOK = Path(__file__).resolve().parent.parent
VERI = KOK / "data" / "islenmis" / "veri.csv"
KALAN_CSV = KOK / "data" / "islenmis" / "kalan_saat.csv"
CIKTI = Path(__file__).resolve().parent / "cikti" / "regresyon.json"
TR = timezone(timedelta(hours=3))
GIRDILER = ["toprak_yuzde", "nem_egimi", "vpd_kpa", "isik_yuzde", "isitici"]  # Alınan kararlar, 15 Aralık
PENCERELER = [6, 12, 24, 48]  # eğim uzatma pencereleri, saat (Alınan kararlar, 16 Aralık)
HEDEF_TOLERANS = pd.Timedelta(minutes=10)  # ufuk sonrası ölçüm bu kadar yakınsa hedef sayılır


def kisa(t):
    return t.strftime("%d.%m %H:%M")


def mae(tahmin, gercek):
    """Boş tahminli satırlar sayılmaz. Dönüş: (MAE, satır sayısı)."""
    t, g = np.asarray(tahmin, dtype=float), np.asarray(gercek, dtype=float)
    m = ~np.isnan(t)
    return (float(np.mean(np.abs(t[m] - g[m]))) if m.any() else np.nan), int(m.sum())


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

    # ---- Eğim pencereleri (tüm satırlar) ----
    aralik_saat = v["zaman"].diff().median().total_seconds() / 3600  # ölçüm aralığı (kartta BULUT_ARALIGI_SN)
    for p in PENCERELER:
        egim, dolu = pencere_egimi(v["zaman"], v["toprak_yuzde"], p, aralik_saat)
        v[f"egim_{p}"] = np.where(dolu >= EN_AZ_DOLULUK * p, egim, np.nan)
        v[f"dolu_{p}"] = dolu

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
    test_hepsi = d[d["zaman"] > bolme]
    test = test_hepsi.dropna(subset=[f"egim_{p}" for p in PENCERELER])  # yöntemler aynı satırlarda
    if len(egitim) < 10 or len(test) < 10:
        sys.exit(f"Eğitim ({len(egitim)}) ya da test ({len(test)}) çok az satır; --test-orani ya da --ufuk değiştir")

    lr = LinearRegression().fit(egitim[GIRDILER], egitim["hedef"])
    yontemler = {
        "regresyon": lambda x: lr.predict(x[GIRDILER]),
        "degismez": lambda x: x["toprak_yuzde"],
        # Kartın kalan saat yöntemi: o anki eğim ufuk boyunca sürer (eğitim gerekmez)
        **{f"egim_uzatma_{p}sa": (lambda x, p=p: x["toprak_yuzde"] + x[f"egim_{p}"] * a.ufuk) for p in PENCERELER},
    }
    satirlar = []
    for ad, f in yontemler.items():
        e_mae, e_n = mae(f(egitim), egitim["hedef"])
        t_mae, t_n = mae(f(test), test["hedef"])
        satirlar.append({"yontem": ad, "egitim_mae": round(e_mae, 3), "egitim_satir": e_n,
                         "test_mae": round(t_mae, 3), "test_satir": t_n})
    tablo = pd.DataFrame(satirlar).set_index("yontem")
    egim_satirlari = tablo.loc[[f"egim_uzatma_{p}sa" for p in PENCERELER]]
    pencere = PENCERELER[int(np.argmin(egim_satirlari["test_mae"].to_numpy()))]

    # ---- Kalan saat ve modelin durumu (tüm satırlar, seçilen pencereyle) ----
    agac = agac_tahmin(sm["dugumler"], v[sm["girdiler"]].to_numpy(dtype=float), sm["girdiler"])
    egim_ham, dolu = pencere_egimi(v["zaman"], v["toprak_yuzde"], pencere, aralik_saat)
    kalan = sula_esigine_saat(v["toprak_yuzde"], egim_ham, dolu, esik, pencere)
    durum = np.where(agac == 1, 2, np.where(kalan < yakinda_saat, 1, 0))
    k = pd.DataFrame({
        "zaman": v["zaman"].map(lambda t: t.isoformat(timespec="seconds")),
        "toprak_yuzde": v["toprak_yuzde"], f"egim_{pencere}sa": np.round(egim_ham, 4),
        "dolu_saat": np.round(dolu, 2), "agac_sula": agac, "sula_esigine_saat": np.round(kalan.astype(float), 2),
        "model_durum": durum, "kart_durum": v["durum"].astype("Int64"), "parca": v["parca"],
    })
    k.to_csv(KALAN_CSV, index=False, encoding="utf-8")

    # ---- Ekrana ----
    ad = {0: "NORMAL", 1: "YAKINDA_SULA", 2: "SULA"}
    print(f"Toprak nemi tahmini, {a.ufuk:g} saat ileri (B; hedefi olmayan {hedefsiz}, girdisi boş {eksik} satır atıldı)")
    print(f"  eğitim: {kisa(egitim['zaman'].min())} - {kisa(egitim['zaman'].max())}, {len(egitim)} satır")
    print(f"  test:   {kisa(test['zaman'].min())} - {kisa(test['zaman'].max())}, {len(test)} satır "
          f"(bölme {kisa(bolme)}; aradaki {a.ufuk:g} saat eğitime girmedi; dört pencerenin dolu olmadığı "
          f"{len(test_hepsi) - len(test)} test satırı çıkarıldı)")
    print("\n" + tablo.to_string())
    print("\nKatsayılar: " + ", ".join(f"{g} {c:+.4f}" for g, c in zip(GIRDILER, lr.coef_)) + f", sabit {lr.intercept_:+.3f}")

    print(f"\nKalan saat penceresi: {pencere} saat (testte en düşük eğim uzatma MAE'si); "
          f"en az %{EN_AZ_DOLULUK * 100:.0f} dolu = {EN_AZ_DOLULUK * pencere:g} saat veri")
    print(f"SULA eşiği (son model): %{esik:.2f}; YAKINDA_SULA: kalan saat < {yakinda_saat:g} (config.h); "
          f"eğim < {EGIM_EN_AZ} %/sa değilse kalan saat yok")
    son = v.iloc[-1]
    ks = kalan[-1]
    print(f"Son ölçüm {kisa(son['zaman'])}: toprak %{son['toprak_yuzde']:.1f}, {pencere} sa eğim {egim_ham[-1]:.4f} %/sa "
          f"(dolu {dolu[-1]:.1f} sa) -> kalan saat {'yok' if np.isnan(ks) else f'{ks:.1f}'}, "
          f"model {ad[int(durum[-1])]}, kart {ad.get(int(son['durum']), '?')}")
    b_mask = (v["parca"] == "B").to_numpy()
    print("B'de modelin durumu: " + ", ".join(f"{ad[x]} {int(((durum == x) & b_mask).sum())}" for x in (0, 1, 2)))

    sonuc = {
        "olusturma": datetime.now(TR).isoformat(timespec="seconds"),
        "veri_son": v["zaman"].max().isoformat(timespec="seconds"),
        "kalan_saat": {
            "sula_esigi_toprak_yuzde": esik,
            "esik_yakinda_saat": yakinda_saat,
            "egim_en_az": EGIM_EN_AZ,
            "pencere_saat": pencere,
            "en_az_doluluk": EN_AZ_DOLULUK,
            "olcum_araligi_dk": round(aralik_saat * 60, 3),
            "aciklama": "egim: son pencere_saat saatteki toprağa en küçük kareler eğimi (%/saat); dolu süre: "
                        "penceredeki ölçüm sayısı x ölçüm aralığı. Dolu süre >= en_az_doluluk x pencere_saat, "
                        "egim < egim_en_az ve toprak > eşik ise kalan saat = (toprak - eşik) / -egim. "
                        "Ağaç SULA değilse ve kalan saat < esik_yakinda_saat ise YAKINDA_SULA.",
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
