"""Sonuç özeti (T11): ml/sonuclar.md ve slayt grafikleri.

Önce sırayla: tools/veri_indir.py, ml/veri_hazirla.py, ml/karar_agaci.py, ml/regresyon.py.
Bu betik onların çıktılarını okur (data/raw/, data/islenmis/veri.csv, ml/cikti/*.json) ve gözlem
günlüğünden olayları alır; çıktılar veri.csv'den eski veriyle üretildiyse uyarır.

Çıktı:
  ml/sonuclar.md                  veri envanteri, MAE tablosu, karışıklık matrisi, kart alarmları,
                                  eşiğin günlük değişimi, Edge Impulse (varsa), sınırlamalar
  ml/cikti/esik_gunluk.png        12 Ara'dan 20 Ara'ya her gün sonuna kadarki veriyle son modelin eşiği
                                  ve B'nin o güne kadarki en düşük toprağı
  ml/cikti/dongu2_toprak.png      Döngü 2'nin toprak nemi (ThingSpeak dahil), olaylar işaretli

Kullanım: python ml/sonuclar.py [--edge-impulse DOGRULUK]   (DOGRULUK 0-1 arası, kullanıcıdan)
"""

import argparse
import json
import re
import sys
from datetime import datetime, timedelta, timezone
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.dates as mdates  # noqa: E402
import matplotlib.pyplot as plt  # noqa: E402
import pandas as pd  # noqa: E402

ML = Path(__file__).resolve().parent
KOK = ML.parent
sys.path.insert(0, str(KOK / "tools"))
import veri_envanteri as env  # noqa: E402
from karar_agaci import egit  # noqa: E402

VERI = KOK / "data" / "islenmis" / "veri.csv"
GUNLUK = KOK / "data" / "gozlem_gunlugu.csv"
AYAR = ML / "ayar.json"
AGAC_JSON = ML / "cikti" / "karar_agaci.json"
REGRESYON_JSON = ML / "cikti" / "regresyon.json"
CIKTI_MD = ML / "sonuclar.md"
ESIK_PNG = ML / "cikti" / "esik_gunluk.png"
DONGU_PNG = ML / "cikti" / "dongu2_toprak.png"
TR = timezone(timedelta(hours=3))
GUN_BAS, GUN_SON = "2026-12-12", "2026-12-20"  # eşiğin günlük değişimi (Alınan kararlar, 16 Aralık)
BOSLUK = pd.Timedelta(minutes=15)  # grafikte çizgi bundan uzun boşlukta kesilir
DURUM = {0: "NORMAL", 1: "YAKINDA_SULA", 2: "SULA"}

# Grafik renkleri (dataviz varsayılan paleti, açık zemin): seri 1-3 ve yazı/ızgara tonları
MAVI, TURUNCU, CAMGOBEGI = "#257de0", "#f47230", "#00b894"
YAZI, YAZI2, IZGARA, EKSEN = "#191919", "#666666", "#e7e7e7", "#c2c2c2"


def kisa(t):
    return t.strftime("%d.%m %H:%M")


def zamana(seri):
    return pd.to_datetime(seri, utc=True, format="ISO8601").dt.tz_convert(TR)


def md_tablo(df, index=False):
    d = df.reset_index() if index else df
    satirlar = ["| " + " | ".join(map(str, d.columns)) + " |", "|" + "---|" * len(d.columns)]
    satirlar += ["| " + " | ".join(map(str, r)) + " |" for r in d.itertuples(index=False)]
    return "\n".join(satirlar)


def sayi(x, ondalik=1):
    return "-" if pd.isna(x) else f"{x:.{ondalik}f}".replace(".", ",")


def eksen_sade(ax):
    ax.grid(axis="y", color=IZGARA, linewidth=1)
    ax.set_axisbelow(True)
    for k in ("top", "right", "left"):
        ax.spines[k].set_visible(False)
    ax.spines["bottom"].set_color(EKSEN)
    ax.tick_params(colors=YAZI2, length=0)


# ---------- Bölümler ----------

def envanter_bolumu(v):
    """Kaynak başına kayıt, veri olan saat ve 1 saatten uzun boşluklar; parça başına etiketli saat."""
    k = env.kaynaklari_oku()
    satirlar, uzun = [], []
    for ad, z in k.items():
        _, b = env.bosluklari_bul(z, 1.5)
        saat = z.dt.floor("h")
        toplam = int((saat.iloc[-1] - saat.iloc[0]) / pd.Timedelta(hours=1)) + 1
        b1 = b[b["sure_saat"] >= 1]
        satirlar.append({"kaynak": ad, "kayıt": len(z), "ilk": kisa(z.iloc[0]), "son": kisa(z.iloc[-1]),
                         "veri olan saat": f"{saat.nunique()} / {toplam}",
                         "1 sa'ten uzun boşluk": f"{len(b1)} ({sayi(b1['sure_saat'].sum())} sa)"})
        uzun += [f"- `{ad}`: {kisa(r.baslangic)} → {kisa(r.bitis)} ({sayi(r.sure_saat)} sa)" for r in b1.itertuples()]
    e = v[v["karar"].notna()]
    parca = e.groupby(["parca", "bolum", "karar"], sort=False).agg(
        satir=("zaman", "size"), saat=("zaman", lambda z: z.dt.floor("h").nunique()),
        ilk=("zaman", "min"), son=("zaman", "max")).reset_index()
    parca["ilk"], parca["son"] = parca["ilk"].map(kisa), parca["son"].map(kisa)
    parca.columns = ["parça", "bölüm", "karar", "satır", "etiketli saat", "ilk", "son"]
    return [
        "## Veri envanteri", "",
        "Kaynak başına (`tools/veri_envanteri.py` ile aynı hesap; boşluk: olağan aralığın 1,5 katından uzun ara):", "",
        md_tablo(pd.DataFrame(satirlar)), "",
        "1 saatten uzun boşluklar:", "", *uzun, "",
        "Model için kullanılabilir (etiketli) veri, `data/islenmis/veri.csv`:", "",
        md_tablo(parca), "",
        f"Etiket dışı {int(v['karar'].isna().sum())} satır (5 Ara 14:51 – 6 Ara 08:40, SULAMA modelde yok).", "",
    ]


def mae_bolumu(rj):
    tt = rj["toprak_tahmini"]
    ks = rj["kalan_saat"]
    satir = [{"yöntem": ad.replace("_", " "), "eğitim MAE": sayi(m["egitim_mae"], 3), "eğitim satır": m["egitim_satir"],
              "test MAE": sayi(m["test_mae"], 3), "test satır": m["test_satir"]} for ad, m in tt["mae"].items()]
    b = tt["bolme"]
    return [
        f"## Toprak nemi tahmini (T7), {tt['ufuk_saat']:g} saat ileri", "",
        f"B zamana göre bölündü: son %{b['test_orani'] * 100:.0f} test, bölme anı {b['bolme_ani']}; eğitim bölmeden "
        f"{tt['ufuk_saat']:g} saat önce biter. Testte yöntemler aynı satırlarda karşılaştırıldı. MAE puan (yüzde puanı).", "",
        md_tablo(pd.DataFrame(satir)), "",
        f"Kalan saat penceresi: **{ks['pencere_saat']} saat** (eğim uzatmanın testte en düşük MAE'si; eğitimde de "
        f"sıralama aynı), en az %{ks['en_az_doluluk'] * 100:.0f} dolu veriyle.", "",
    ]


def agac_bolumu(aj):
    d, s = aj["degerlendirme_modeli"], aj["son_model"]
    km = d["test"]["karisiklik"]
    tablo = pd.DataFrame([{"gerçek \\ tahmin": g, "SULA": km[g]["SULA"], "NORMAL": km[g]["NORMAL"]} for g in ("SULA", "NORMAL")])
    return [
        "## Karar ağacı (T8)", "",
        "| model | eğitim | toprak eşiği (SULA: ≤) | eğitimde en düşük NORMAL |", "|---|---|---|---|",
        f"| değerlendirme | 4 Ara kuru + A ({d['satir']} satır) | %{sayi(d['sula_esigi_toprak_yuzde'], 2)} | "
        f"%{sayi(d['egitimde_en_dusuk_normal'])} |",
        f"| son (karta giden) | tüm etiketli ({s['satir']} satır) | %{sayi(s['sula_esigi_toprak_yuzde'], 2)} | "
        f"%{sayi(s['egitimde_en_dusuk_normal'])} |", "",
        f"Test (5 Ara kuru + B, {d['test']['satir']} satır), doğruluk {sayi(d['test']['dogruluk'], 3)}:", "",
        md_tablo(tablo), "",
    ]


def kart_bolumu(v):
    b = v[(v["parca"] == "B") & (v["karar"] == "NORMAL") & v["durum"].notna()]
    say = b["durum"].astype(int).map(DURUM).value_counts()
    satir = [{"kartın durumu": ad, "satır": int(say.get(ad, 0)), "oran": f"%{sayi(100 * say.get(ad, 0) / len(b))}"}
             for ad in DURUM.values()]
    return [
        "## Kartın elle konmuş kuralının alarmları", "",
        f"B'nin NORMAL etiketli {len(b)} satırında kartın gönderdiği `durum` (kural: toprak ≤ %25 SULA, ≤ %40 ya da "
        "eğimle 24 saatten az kaldıysa YAKINDA_SULA):", "",
        md_tablo(pd.DataFrame(satir)), "",
    ]


def esik_gunluk(v):
    """Her gün sonuna kadarki etiketli veriyle son model; eşik ve B'nin o güne kadarki en düşük toprağı."""
    e = v[v["karar"].notna()]
    son_veri = v["zaman"].max()
    satirlar = []
    for gun in pd.date_range(GUN_BAS, GUN_SON, freq="D", tz=TR):
        bitis = gun + pd.Timedelta(days=1)
        if gun > son_veri:
            break
        alt = e[e["zaman"] < bitis]
        r = egit(alt, f"{gun:%d.%m}")
        b = alt[(alt["parca"] == "B") & (alt["karar"] == "NORMAL")]["toprak_yuzde"]
        satirlar.append({"gun": gun, "tam": bitis <= son_veri, "esik": r["esik"], "b_min": float(b.min())})
    return pd.DataFrame(satirlar)


def esik_grafigi(g):
    fig, ax = plt.subplots(figsize=(8, 4.2))
    x = g["gun"].dt.tz_localize(None)
    for sutun, renk, ad in (("b_min", TURUNCU, "B'nin en düşük toprağı"), ("esik", MAVI, "Ağacın SULA eşiği")):
        ax.plot(x, g[sutun], color=renk, linewidth=2, marker="o", markersize=7,
                markeredgecolor="white", markeredgewidth=2, label=ad)
        ax.annotate(f"{ad}: %{sayi(g[sutun].iloc[-1])}", (x.iloc[-1], g[sutun].iloc[-1]), xytext=(8, 0),
                    textcoords="offset points", va="center", color=YAZI, fontsize=9)
    ax.set_ylim(0, max(30, g["b_min"].max() + 3))
    ax.set_ylabel("Toprak nemi (%)", color=YAZI2)
    ax.xaxis.set_major_formatter(mdates.DateFormatter("%d.%m"))
    ax.xaxis.set_major_locator(mdates.DayLocator())
    eksen_sade(ax)  # iki seri uçlarında adlarıyla yazılı; ayrı açıklama kutusu yok
    ax.set_title("Eşik, B kurudukça iniyor: her gün sonuna kadarki veriyle son model", loc="left", color=YAZI, fontsize=11)
    ax.margins(x=0.08)
    fig.subplots_adjust(right=0.72)
    fig.savefig(ESIK_PNG, dpi=150, bbox_inches="tight")
    plt.close(fig)


def dongu2_grafigi(v, gunluk, dongu2_bas):
    d = v[v["zaman"] >= dongu2_bas].sort_values("zaman")
    x = d["zaman"].dt.tz_localize(None)
    # Boşlukta çizgi kesilsin: aradaki boşluğa NaN nokta ekle
    parcalar, onceki = [], None
    for t, deger in zip(x, d["toprak_yuzde"]):
        if onceki is not None and t - onceki > BOSLUK:
            parcalar.append((onceki + pd.Timedelta(seconds=1), float("nan")))
        parcalar.append((t, deger))
        onceki = t
    px, py = zip(*parcalar)

    fig, ax = plt.subplots(figsize=(11, 4.4))
    # Isıtıcı ve lamba açık aralıkları (veri.csv'deki 0/1 sütunlarından)
    for sutun, renk, ad in (("isitici", TURUNCU, "Isıtıcı açık"), ("lamba", CAMGOBEGI, "Lamba açık")):
        acik = d[sutun].fillna(0).astype(int).to_numpy()
        ilk = True
        i = 0
        while i < len(acik):
            if acik[i] == 1:
                j = i
                while j + 1 < len(acik) and acik[j + 1] == 1:
                    j += 1
                ax.axvspan(x.iloc[i], x.iloc[j], color=renk, alpha=0.18, linewidth=0, label=ad if ilk else None)
                ilk = False
                i = j + 1
            else:
                i += 1
    ax.plot(px, py, color=MAVI, linewidth=1.6, label="Toprak nemi")

    # Olaylar: sulama, toparlanma, taşınma (yer_degisti notlarından "taşın" geçenler)
    olaylar = gunluk[(gunluk["zaman"] >= dongu2_bas) & (
        gunluk["olay"].isin(["sulama", "toparlandi"])
        | ((gunluk["olay"] == "yer_degisti") & gunluk["aciklama"].fillna("").str.contains("taşın")))]
    adlar = {"sulama": "Sulama", "toparlandi": "Toparlandı", "yer_degisti": "Taşınma"}
    for i, r in enumerate(olaylar.itertuples()):
        t = r.zaman.tz_localize(None)
        ax.axvline(t, color=YAZI2, linewidth=1.2, linestyle=(0, (6, 4)))
        # Etiket grafik alanının üstünde (veriyi örtmesin); yakın olaylar çakışmasın diye iki sıra
        ax.text(t, 1.01 + 0.07 * (i % 2), f"{adlar[r.olay]} {r.zaman:%d.%m %H:%M}", transform=ax.get_xaxis_transform(),
                ha="center", va="bottom", color=YAZI, fontsize=8, clip_on=False)
    ax.set_ylabel("Toprak nemi (%)", color=YAZI2)
    ax.xaxis.set_major_formatter(mdates.DateFormatter("%d.%m"))
    ax.xaxis.set_major_locator(mdates.DayLocator())
    eksen_sade(ax)
    ax.legend(loc="upper right", frameon=False, labelcolor=YAZI, fontsize=9)
    ax.set_title("Döngü 2: toprak nemi (ThingSpeak ve Supabase; 7-11 Ara veri yok, A ve B ölçeği farklı)",
                 loc="left", color=YAZI, fontsize=11, pad=34)
    fig.savefig(DONGU_PNG, dpi=150, bbox_inches="tight")
    plt.close(fig)


def sinirlamalar(rj):
    mae = rj["toprak_tahmini"]["mae"]
    reg, deg = mae["regresyon"]["test_mae"], mae["degismez"]["test_mae"]
    regresyon = (f"regresyon \"değişmez\" tahminini az farkla geçti (test MAE {sayi(reg, 3)} ve {sayi(deg, 3)}), "
                 "ama ısıtıcının etkisini öğrenemedi (katsayısı 0)" if reg < deg else
                 f"regresyon \"değişmez\" tahminini geçemedi (test MAE {sayi(reg, 3)} ve {sayi(deg, 3)})")
    return [
        "## Sınırlamalar", "",
        "- Kullanılabilir tek sarkma olayı var (Döngü 1); sarkmadan önceki saatlerin verisi yok. 12 Ara 00:45 sarkması "
        "taşınma günü olduğu için etiket başlangıcı sayılmadı.",
        "- Döngü 2'de 7 Ara 18:26 – 11 Ara 19:56 arası 4 günlük boşluk var (T420 interneti paylaşmadı).",
        "- 11 Ara'da düzenek taşındı ve toprak sensörü yeniden takıldı: A ve B'nin toprak yüzdeleri aynı ölçekte değil.",
        "- 13 Ara'dan itibaren ısıtıcı, 16 Ara'da lamba da kullanıldı (açık saatleri günlükte). Regresyonun eğitim "
        f"döneminde ısıtıcı hiç açık değildi; {regresyon}.",
        "- Ağacın toprak eşiği %0 ile en düşük NORMAL değer arasındaki boşluğun ortasıdır; o aralıkta veri yok. Test "
        "başarısı bu yüzden yüksek çıkar ve eşiğin doğruluğunu göstermez. Son modelin eşiği B kurudukça iner (grafik).",
        "- Not: günlükte 1 Ara 14:29'da toprak ~%7 iken bitki dikti, sarkma birkaç saat sonra geldi (eğitim verisi değil; "
        "sensör sonradan yeniden takıldı).",
        "- Kalan saat penceresi (48 saat) test üzerinde seçildi; eğitimde de sıralama aynı, ama eğitimde 48 saatin dolu "
        "olduğu satır az.", "",
    ]


def main():
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    sys.stderr.reconfigure(encoding="utf-8", errors="replace")
    ap = argparse.ArgumentParser(description="Sonuç özeti: ml/sonuclar.md ve grafikler")
    ap.add_argument("--edge-impulse", type=float, help="Edge Impulse test doğruluğu (0-1), kullanıcıdan")
    a = ap.parse_args()

    v = pd.read_csv(VERI)
    v["zaman"] = zamana(v["zaman"])
    gunluk = pd.read_csv(GUNLUK)
    gunluk["zaman"] = zamana(gunluk["zaman"])
    ayar = json.loads(AYAR.read_text(encoding="utf-8"))
    aj = json.loads(AGAC_JSON.read_text(encoding="utf-8"))
    rj = json.loads(REGRESYON_JSON.read_text(encoding="utf-8"))

    veri_son = v["zaman"].max()
    uyarilar = []
    for ad, j in (("karar_agaci.json", aj), ("regresyon.json", rj)):
        if pd.Timestamp(j["veri_son"]) != veri_son:
            uyarilar.append(f"`ml/cikti/{ad}` {j['veri_son']} verisiyle üretilmiş, veri.csv {veri_son.isoformat()}'a "
                            "kadar: önce `python ml/karar_agaci.py` ve `python ml/regresyon.py`.")
    for u in uyarilar:
        print("UYARI: " + re.sub(r"`", "", u))

    g = esik_gunluk(v)
    esik_grafigi(g)
    kuru5 = next(p for p in ayar["parcalar"] if p["ad"] == "kuru_5ara")
    dongu2_bas = pd.Timestamp(kuru5["bit"]).tz_convert(TR)  # Döngü 2: 5 Ara sulaması
    dongu2_grafigi(v, gunluk, dongu2_bas)

    esik_tablo = pd.DataFrame({
        "gün sonu": g["gun"].dt.strftime("%d.%m") + g["tam"].map({True: "", False: " (gün bitmedi)"}),
        "ağacın eşiği": g["esik"].map(lambda x: f"%{sayi(x, 2)}"),
        "B'nin en düşük toprağı": g["b_min"].map(lambda x: f"%{sayi(x)}"),
    })
    ei = (f"Edge Impulse test doğruluğu: **{sayi(a.edge_impulse * 100)}%** (kullanıcıdan)." if a.edge_impulse is not None
          else "Bekleniyor: Edanur'un cevabına göre bu bölüm dolacak ya da çıkacak (değer gelirse "
               "`python ml/sonuclar.py --edge-impulse 0.87` gibi verilir).")

    md = [
        "# Sonuç özeti", "",
        f"Üretim: {datetime.now(TR).isoformat(timespec='seconds')}. Veri: {veri_son.isoformat()}'a kadar. "
        "Komut: `python ml/sonuclar.py` (önce veri_indir, veri_hazirla, karar_agaci, regresyon).", "",
        *([("> " + u) for u in uyarilar] + [""] if uyarilar else []),
        *envanter_bolumu(v),
        *mae_bolumu(rj),
        *agac_bolumu(aj),
        "## Eşiğin günlere göre değişimi", "",
        "Her gün sonuna kadarki etiketli veriyle son model yeniden eğitildi. Eşik, %0 ile B'nin o güne kadarki en "
        "düşük toprağı arasındaki boşluğun ortasıdır.", "",
        md_tablo(esik_tablo), "",
        f"![Eşiğin günlük değişimi](cikti/{ESIK_PNG.name})", "",
        *kart_bolumu(v),
        "## Döngü 2'nin toprak nemi", "",
        f"![Döngü 2 toprak nemi](cikti/{DONGU_PNG.name})", "",
        "## Edge Impulse", "", ei, "",
        *sinirlamalar(rj),
    ]
    CIKTI_MD.write_text("\n".join(md) + "\n", encoding="utf-8")
    print(f"\n{CIKTI_MD.relative_to(KOK).as_posix()}, {ESIK_PNG.relative_to(KOK).as_posix()}, "
          f"{DONGU_PNG.relative_to(KOK).as_posix()} yazıldı")
    print(esik_tablo.to_string(index=False))


if __name__ == "__main__":
    main()
