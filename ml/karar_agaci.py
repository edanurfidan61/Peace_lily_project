"""Karar ağacı (asıl karar modeli): SULA / NORMAL.

Girdi:  data/islenmis/veri.csv (python ml/veri_hazirla.py)
Çıktı (ml/cikti/):
  karar_agaci.json                son model (karta gidecek; T7 ve web için) ve değerlendirme modeli
  karar_agaci_rapor.md            eşikler, test karışıklık matrisleri, kart karşılaştırması, B'nin gidişi
  karar_agaci_degerlendirme.png   değerlendirme modelinin çizimi
  karar_agaci_son.png             son modelin çizimi (slayt için)

İki model eğitilir (IMPLEMENTATION_PLAN.md > Alınan kararlar, 15 ve 20 Aralık):
  değerlendirme: eğitim 4 Ara kuru parça ve A, test 5 Ara kuru parça ve B (zamana göre bölme);
                 C parçası (18 Ara sarkması, sensör yeniden oturdu) ayrı tabloda test edilir
  son model: tüm etiketli satırlar (B ve C dahil); karta C başlık dosyası olarak bu gider (T7)
Eksik değerli satırlar atılmaz (sklearn'ün eksik değer desteği). Ağaç toprak dışında bir girdiyle
bölerse o girdi çıkarılıp yeniden eğitilir: eğitimde sınıf ile dönem aynı olduğundan böyle bir bölme
dönem farkını izler. Karar toprağa dayanır. Her adım rapora yazılır.

Kullanım: python ml/karar_agaci.py
"""

import json
import sys
from datetime import datetime, timedelta, timezone
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
import numpy as np  # noqa: E402
import pandas as pd  # noqa: E402
import sklearn  # noqa: E402
from sklearn.tree import DecisionTreeClassifier, plot_tree  # noqa: E402

KOK = Path(__file__).resolve().parent.parent
VERI = KOK / "data" / "islenmis" / "veri.csv"
CIKTI = Path(__file__).resolve().parent / "cikti"
TR = timezone(timedelta(hours=3))

GIRDILER = ["toprak_yuzde", "nem_egimi", "vpd_kpa", "isik_yuzde"]  # Alınan kararlar, 15 Aralık
AGAC = {"max_depth": 3, "class_weight": "balanced", "random_state": 0}
# class_weight ağırlıklarının toplamındaki yuvarlama saf bir düğümü saf değilmiş gibi gösterip kazancı
# sıfır olan bölmeler (iki kolu da aynı sınıf) üretiyor. Bu eşik onları engeller; tahmin değişmez
# (main() korumasız modelle tüm satırlarda karşılaştırır).
SIFIR_KAZANC = 1e-9
SINIFLAR = ["SULA", "NORMAL"]
DURUM_ADI = {0: "NORMAL", 1: "YAKINDA_SULA", 2: "SULA"}
B_EGIM_SAAT = 48  # B'nin gidişi için son kaç saatin eğimine bakılır


def kisa(t):
    return t.strftime("%d.%m %H:%M")


def md_tablo(df, index=True):
    d = df.reset_index() if index else df
    satirlar = ["| " + " | ".join(map(str, d.columns)) + " |", "|" + "---|" * len(d.columns)]
    satirlar += ["| " + " | ".join(map(str, r)) + " |" for r in d.itertuples(index=False)]
    return "\n".join(satirlar)


def bolmeler(m, X, parca, girdiler):
    """Her bölme düğümü: girdi, eşik, boş değerin yönü ve iki koldaki eğitim satırlarının parçaları."""
    t = m.tree_
    yol = m.decision_path(X).toarray().astype(bool)
    sonuc = []
    for n in range(t.node_count):
        if t.feature[n] < 0:
            continue
        sol, sag = t.children_left[n], t.children_right[n]
        sonuc.append({
            "dugum": n,
            "girdi": girdiler[t.feature[n]],
            "esik": float(t.threshold[n]),
            "bos_sola": bool(t.missing_go_to_left[n]),
            "sol_parcalar": parca[yol[:, sol]].value_counts().to_dict(),
            "sag_parcalar": parca[yol[:, sag]].value_counts().to_dict(),
        })
    return sonuc


def egit(veri, ad):
    """Toprak dışı bölme kalmayana kadar eğitir. Çıkarılan girdiler ve bölmeleri kayda geçer."""
    girdiler, cikarilan = list(GIRDILER), []
    y, parca = veri["karar"], veri["parca"]
    while True:
        X = veri[girdiler]
        m = DecisionTreeClassifier(**AGAC, min_impurity_decrease=SIFIR_KAZANC).fit(X, y)
        b = bolmeler(m, X, parca, girdiler)
        disarida = sorted({x["girdi"] for x in b if x["girdi"] != "toprak_yuzde"}, key=girdiler.index)
        if not disarida:
            break
        for g in disarida:
            cikarilan.append({"girdi": g, "bolmeler": [x for x in b if x["girdi"] == g]})
            print(f"{ad}: ağaç '{g}' ile böldü, girdi çıkarılıp yeniden eğitiliyor")
        girdiler = [g for g in girdiler if g not in disarida]

    toprak = [x for x in b if x["girdi"] == "toprak_yuzde"]
    if not toprak:
        sys.exit(f"{ad}: ağaç toprakla bölmüyor; karar toprağa dayanmalı. Kullanıcıya sor.")
    esik = toprak[0]["esik"] if len(toprak) == 1 else None
    if esik is None:
        print(f"UYARI {ad}: birden fazla toprak bölmesi var ({[x['esik'] for x in toprak]}); SULA eşiği kullanıcıya sorulmalı")
    sula = veri[y == "SULA"]["toprak_yuzde"]
    normal = veri[y == "NORMAL"]["toprak_yuzde"]
    # Koruma tahmini değiştirmemeli: aynı girdilerle korumasız model, tüm etiketli satırlarda
    ham = DecisionTreeClassifier(**AGAC).fit(veri[girdiler], y)
    tahmin_farki = int((ham.predict(veri[girdiler]) != m.predict(veri[girdiler])).sum())
    if tahmin_farki:
        print(f"UYARI {ad}: sıfır kazanç koruması {tahmin_farki} satırda tahmini değiştirdi")
    return {
        "model": m, "girdiler": girdiler, "cikarilan": cikarilan, "bolmeler": b, "esik": esik,
        "ham_dugum": int(ham.tree_.node_count), "tahmin_farki": tahmin_farki,
        "satir": len(veri), "parcalar": parca.value_counts().to_dict(),
        "en_dusuk_normal": float(normal.min()), "en_yuksek_sula": float(sula.max()),
    }


def dugumler(m, girdiler):
    """JSON için ağaç: her düğüm ya bölme (girdi, eşik, sol, sağ, boş değer yönü) ya yaprak (sınıf)."""
    t = m.tree_
    sonuc = []
    for n in range(t.node_count):
        if t.feature[n] < 0:
            sonuc.append({"dugum": n, "sinif": str(m.classes_[int(np.argmax(t.value[n][0]))]),
                          "egitim_satir": int(t.n_node_samples[n])})
        else:
            sonuc.append({"dugum": n, "girdi": girdiler[t.feature[n]], "esik": float(t.threshold[n]),
                          "sol": int(t.children_left[n]), "sag": int(t.children_right[n]),
                          "bos_sola": bool(t.missing_go_to_left[n]), "egitim_satir": int(t.n_node_samples[n])})
    return sonuc


def sina(model, girdiler, test):
    """Değerlendirme modelinin bir test kümesindeki tahmini: karışıklık matrisi, doğruluk, parça başına doğru."""
    tahmin = pd.Series(model.predict(test[girdiler]), index=test.index)
    karisiklik = pd.crosstab(pd.Categorical(test["karar"], SINIFLAR), pd.Categorical(tahmin, SINIFLAR),
                             rownames=["gerçek"], colnames=["tahmin"], dropna=False)
    dogru = tahmin == test["karar"]
    return {"satir": len(test), "dogru": int(dogru.sum()), "dogruluk": float(dogru.mean()), "karisiklik": karisiklik,
            "parca": dogru.groupby(test["parca"], sort=False).agg(["sum", "size"])}


def egim_ve_gecis(b, esikler):
    """B'nin son ölçümü, son B_EGIM_SAAT saatteki eğimi (en küçük kareler, %/saat) ve bu eğimle her eşiğe iniş zamanı."""
    son_t, son = b["zaman"].iloc[-1], float(b["toprak_yuzde"].iloc[-1])
    p = b[b["zaman"] > son_t - pd.Timedelta(hours=B_EGIM_SAAT)]
    x = (p["zaman"] - son_t).dt.total_seconds().to_numpy() / 3600
    egim = float(np.polyfit(x, p["toprak_yuzde"].to_numpy(dtype=float), 1)[0])
    gecis = {}
    for ad, e in esikler.items():
        if e is None:
            gecis[ad] = "eşik belirsiz"
        elif son <= e:
            gecis[ad] = "zaten eşiğin altında"
        elif egim >= 0:
            gecis[ad] = "bu eğimle eşiğe inmiyor"
        else:
            saat = (son - e) / -egim
            gecis[ad] = f"{(son_t + pd.Timedelta(hours=saat)).strftime('%d.%m.%Y %H:%M')} (~{saat / 24:.1f} gün sonra)"
    return {"son_zaman": son_t, "son": son, "egim": egim, "satir": len(p), "gecis": gecis}


def ciz(m, girdiler, yol, baslik):
    fig, ax = plt.subplots(figsize=(7, 4.5))
    plot_tree(m, feature_names=girdiler, class_names=list(m.classes_), filled=True, impurity=False,
              rounded=True, ax=ax, fontsize=10)
    ax.set_title(baslik)
    fig.tight_layout()
    fig.savefig(yol, dpi=150)
    plt.close(fig)


def main():
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    v = pd.read_csv(VERI)
    v["zaman"] = pd.to_datetime(v["zaman"], utc=True, format="ISO8601").dt.tz_convert(TR)
    e = v[v["karar"].notna()].copy()
    egitim, test, ek_test = e[e["bolum"] == "egitim"], e[e["bolum"] == "test"], e[e["bolum"] == "ek_test"]

    deg = egit(egitim, "Değerlendirme modeli")
    son = egit(e, "Son model")

    # Test (değerlendirme modeli): 5 Ara kuru + B ve ayrı tabloda C
    t1 = sina(deg["model"], deg["girdiler"], test)
    t2 = sina(deg["model"], deg["girdiler"], ek_test) if len(ek_test) else None

    # Kartın kuralı: gönderdiği durum ile karar aynı satırlarda
    k = e[e["durum"].notna()].copy()
    k["durum_adi"] = k["durum"].astype(int).map(DURUM_ADI)
    kart = pd.crosstab([k["parca"], k["karar"]], pd.Categorical(k["durum_adi"], list(DURUM_ADI.values())),
                       dropna=False).loc[lambda x: x.sum(axis=1) > 0]
    kart.columns.name = "kartın durumu"
    kart_uyum = float(((k["durum"] == 2) == (k["karar"] == "SULA")).mean())

    # B'nin gidişi
    b = v[v["parca"] == "B"].dropna(subset=["toprak_yuzde"]).sort_values("zaman")
    gidis = egim_ve_gecis(b, {"değerlendirme modeli": deg["esik"], "son model": son["esik"]})

    # Çıktılar
    CIKTI.mkdir(exist_ok=True)
    olusturma = datetime.now(TR).isoformat(timespec="seconds")
    veri_son = v["zaman"].max().isoformat(timespec="seconds")

    def model_json(r, aciklama):
        return {
            "aciklama": aciklama,
            "satir": r["satir"], "parcalar": r["parcalar"],
            "girdiler": r["girdiler"],
            "cikarilan_girdiler": [x["girdi"] for x in r["cikarilan"]],
            "sula_esigi_toprak_yuzde": r["esik"],
            "egitimde_en_dusuk_normal": r["en_dusuk_normal"],
            "egitimde_en_yuksek_sula": r["en_yuksek_sula"],
            "dugumler": dugumler(r["model"], r["girdiler"]),
        }

    j = {
        "olusturma": olusturma, "veri_son": veri_son, "sklearn": sklearn.__version__,
        "agac": {**AGAC, "min_impurity_decrease": SIFIR_KAZANC},
        "aciklama": "Eşik karşılaştırması: girdi <= esik ise sol dal. Boş (NaN) girdi bos_sola true ise sola gider. "
                    "sklearn girdileri float32'ye çevirir; eşik float64 olarak saklanır.",
        "son_model": model_json(son, "Karta gidecek model (T7: C başlık dosyası). Tüm etiketli satırlarla eğitildi."),
        "degerlendirme_modeli": {
            **model_json(deg, "Eğitim 4 Ara kuru parça ve A, test 5 Ara kuru parça ve B; ek test C (ayrı tablo)."),
            "test": {"satir": t1["satir"], "dogruluk": t1["dogruluk"],
                     "karisiklik": {g: t1["karisiklik"].loc[g].to_dict() for g in SINIFLAR}},
            "ek_test": None if t2 is None else {
                "parcalar": ek_test["parca"].value_counts().to_dict(), "satir": t2["satir"], "dogruluk": t2["dogruluk"],
                "karisiklik": {g: t2["karisiklik"].loc[g].to_dict() for g in SINIFLAR},
                "aciklama": "C: 18 Ara sarkması; toprak sensörü 18 Ara'da yeniden oturdu, B ile aynı ölçekte olmayabilir."},
        },
    }
    (CIKTI / "karar_agaci.json").write_text(json.dumps(j, ensure_ascii=False, indent=2), encoding="utf-8")
    ciz(deg["model"], deg["girdiler"], CIKTI / "karar_agaci_degerlendirme.png",
        "Değerlendirme modeli (eğitim: 4 Ara kuru + A)")
    ciz(son["model"], son["girdiler"], CIKTI / "karar_agaci_son.png", "Son model (tüm etiketli veri)")

    def model_md(r, ad):
        s = [f"### {ad}", "",
             f"- Eğitim: {r['satir']} satır ({', '.join(f'{p} {n}' for p, n in r['parcalar'].items())})",
             f"- Verilen girdiler: {', '.join(r['girdiler'])}; bölmede kullanılan: "
             f"{', '.join(sorted({x['girdi'] for x in r['bolmeler']}))}"]
        for c in r["cikarilan"]:
            for x in c["bolmeler"]:
                s.append(f"- Çıkarılan girdi: `{c['girdi']}` <= {x['esik']:.4g} (boş değer {'sola' if x['bos_sola'] else 'sağa'}); "
                         f"sol kol {x['sol_parcalar']}, sağ kol {x['sag_parcalar']}")
        if not r["cikarilan"]:
            s.append("- Toprak dışında bir girdiyle bölme yok.")
        s.append(f"- Sıfır kazanç koruması olmadan ağaç {r['ham_dugum']} düğüm; tahmin farkı {r['tahmin_farki']} satır "
                 f"(ek düğümler kazancı sıfır bölmeler, iki kolu aynı sınıf).")
        esik = "belirsiz (birden fazla toprak bölmesi)" if r["esik"] is None else f"**{r['esik']:.2f}**"
        s += [f"- Toprak eşiği: {esik} (`toprak_yuzde` <= eşik ise SULA)",
              f"- Eğitimde en yüksek SULA toprağı: {r['en_yuksek_sula']:.1f}, en düşük NORMAL toprağı: {r['en_dusuk_normal']:.1f}", ""]
        return s

    md = [
        "# Karar ağacı raporu", "",
        f"Oluşturma: {olusturma}. Veri: {veri_son}'a kadar. sklearn {sklearn.__version__}, "
        f"`DecisionTreeClassifier(max_depth=3, class_weight=\"balanced\")`, eksik değerli satırlar dahil; "
        f"kazancı sıfır bölmeler `min_impurity_decrease={SIFIR_KAZANC}` ile engellendi.", "",
        "## Modeller", "",
        *model_md(deg, "Değerlendirme modeli (zamana göre bölme)"),
        *model_md(son, "Son model (karta gidecek)"),
        "## Test (değerlendirme modeli: 5 Ara kuru parça ve B)", "",
        f"Doğruluk: {t1['dogruluk']:.3f} ({t1['dogru']}/{t1['satir']})", "",
        md_tablo(t1["karisiklik"]), "",
        md_tablo(t1["parca"].rename(columns={"sum": "doğru", "size": "satır"})), "",
        *(["## Ek test (değerlendirme modeli: C)", "",
           "C 18 Ara 15:00'ten sonraki SULA satırlarıdır (ilk_sarkma 18 Ara 11:20). Toprak sensörü 18 Ara'da yeniden "
           "oturduğu için C'nin toprak yüzdeleri B ile aynı ölçekte olmayabilir; bu yüzden ayrı tabloda.", "",
           f"Doğruluk: {t2['dogruluk']:.3f} ({t2['dogru']}/{t2['satir']})", "",
           md_tablo(t2["karisiklik"]), ""] if t2 is not None else []),
        "## Kartın kuralıyla karşılaştırma (ek tablo)", "",
        f"Kartın gönderdiği `durum` ile `karar`, aynı satırlarda ({len(k)} satır). Kartın kuralı ikiye indirilince "
        f"(SULA / değil) etiketle aynı olan satır oranı: {kart_uyum:.3f}.", "",
        md_tablo(kart), "",
        "## B'nin gidişi", "",
        f"- Son ölçüm: {kisa(gidis['son_zaman'])}, toprak %{gidis['son']:.1f}",
        f"- Son {B_EGIM_SAAT} saatteki eğim: {gidis['egim']:.4f} %/saat ({gidis['egim'] * 24:.2f} puan/gün, {gidis['satir']} ölçüm)",
        *[f"- Bu eğimle {ad} eşiğine iniş: {g}" for ad, g in gidis["gecis"].items()], "",
        "## Notlar", "",
        *[f"- {ad} modelinin toprak eşiği, eğitimdeki en yüksek SULA (%{r['en_yuksek_sula']:.1f}) ile en düşük NORMAL "
          f"(%{r['en_dusuk_normal']:.1f}) toprak arasındaki boşluktadır; o aralıkta veri yok." for ad, r in
          (("Değerlendirme", deg), ("Son", son))],
        "- Test başarısı bu yüzden yüksek çıkar, eşiğin doğruluğunu göstermez.",
        "- Eşik yorumlanırken: günlükte 1 Ara 14:29'da toprak ~%7 iken bitki dikti, sarkma birkaç saat sonra geldi "
        "(eğitim verisi değil; sensör sonradan yeniden takıldı).",
        "- Eğitimde sınıf ile dönem aynıdır (SULA yalnız kuru parçalarda, NORMAL yalnız A ve B'de); toprak dışı bir "
        "bölme bu yüzden dönem farkını izler ve girdi çıkarılır.",
        "- Döngü 2'de kartın `durum`'u 5 dk önceki eğimle hesaplandı (`durumBelirle` gecikmesi, E5'te düzeltilecek). "
        "Kartın eşikleri dönem dönem değişti (E4 yüklemesi 7 Ara).",
        "- Son model en son veriyle (B ve C dahil) yeniden eğitilir: 19 Aralık prova, son eğitim 20 Aralık akşamı; "
        "karta giden başlık dosyası 20 Aralık akşamki haldir (T7).",
    ]
    (CIKTI / "karar_agaci_rapor.md").write_text("\n".join(md) + "\n", encoding="utf-8")

    print(f"\nDeğerlendirme modeli: girdiler {deg['girdiler']}, eşik {deg['esik']}, eğitimde en düşük NORMAL {deg['en_dusuk_normal']}")
    print(f"Son model:            girdiler {son['girdiler']}, eşik {son['esik']}, eğitimde en düşük NORMAL {son['en_dusuk_normal']}, "
          f"en yüksek SULA {son['en_yuksek_sula']}")
    print(f"Test (5 Ara kuru + B) doğruluğu: {t1['dogruluk']:.3f} ({t1['satir']} satır)\n{t1['karisiklik'].to_string()}")
    if t2 is not None:
        print(f"Ek test (C) doğruluğu: {t2['dogruluk']:.3f} ({t2['satir']} satır)\n{t2['karisiklik'].to_string()}")
    print(f"B: son {kisa(gidis['son_zaman'])} %{gidis['son']:.1f}, son {B_EGIM_SAAT} sa eğim {gidis['egim']:.4f} %/sa")
    for ad, g in gidis["gecis"].items():
        print(f"   {ad} eşiğine iniş: {g}")
    print(f"\nml/cikti/: karar_agaci.json, karar_agaci_rapor.md, karar_agaci_degerlendirme.png, karar_agaci_son.png")


if __name__ == "__main__":
    main()
