"""Sonuç özeti (T11): ml/sonuclar.md ve slayt grafikleri.

Önce sırayla: tools/veri_indir.py, ml/veri_hazirla.py, ml/karar_agaci.py, ml/regresyon.py.
Bu betik onların çıktılarını okur (data/raw/, data/islenmis/veri.csv, ml/cikti/*.json) ve gözlem
günlüğünden olayları alır; çıktılar veri.csv'den eski veriyle üretildiyse uyarır. Edge Impulse
sonucu ml/edge_impulse.json'dan (Edanur'dan gelen değerler; dosya yoksa bölüm "bekleniyor" der).

Çıktı:
  ml/sonuclar.md                  veri envanteri, MAE tablosu, karışıklık matrisi, kart alarmları,
                                  eşiğin günlük değişimi, Edge Impulse (varsa), sınırlamalar
  ml/cikti/esik_gunluk.png        12 Ara'dan 20 Ara'ya her gün sonuna kadarki veriyle son modelin eşiği,
                                  o güne kadarki en yüksek SULA ve en düşük NORMAL (B) toprağı
  ml/cikti/dongu2_toprak.png      Döngü 2'nin toprak nemi (ThingSpeak dahil), olaylar işaretli

Kullanım: python ml/sonuclar.py
"""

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
EDGE_JSON = ML / "edge_impulse.json"
CIKTI_MD = ML / "sonuclar.md"
ESIK_PNG = ML / "cikti" / "esik_gunluk.png"
DONGU_PNG = ML / "cikti" / "dongu2_toprak.png"
TR = timezone(timedelta(hours=3))
GUN_BAS, GUN_SON = "2026-12-12", "2026-12-20"  # eşiğin günlük değişimi (Alınan kararlar, 16 Aralık)
BOSLUK = pd.Timedelta(minutes=15)  # grafikte çizgi bundan uzun boşlukta kesilir
DURUM = {0: "NORMAL", 1: "YAKINDA_SULA", 2: "SULA"}
FOTO_ETIKET = {"dik": "dik", "hafif_sarkmis": "hafif sarkmış", "solmus": "solmuş"}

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

    def karisiklik(t):
        km = t["karisiklik"]
        return md_tablo(pd.DataFrame([{"gerçek \\ tahmin": g, "SULA": km[g]["SULA"], "NORMAL": km[g]["NORMAL"]}
                                      for g in ("SULA", "NORMAL")]))

    def model_satiri(ad, egitim, m):
        return (f"| {ad} | {egitim} ({m['satir']} satır) | %{sayi(m['sula_esigi_toprak_yuzde'], 2)} | "
                f"%{sayi(m['egitimde_en_yuksek_sula'])} | %{sayi(m['egitimde_en_dusuk_normal'])} |")

    md = [
        "## Karar ağacı (T8)", "",
        "| model | eğitim | toprak eşiği (SULA: ≤) | eğitimde en yüksek SULA | eğitimde en düşük NORMAL |",
        "|---|---|---|---|---|",
        model_satiri("değerlendirme", "4 Ara kuru + A", d),
        model_satiri("son (karta giden)", "tüm etiketli: " + ", ".join(s["parcalar"]), s), "",
        "Değerlendirme modelinin testi iki ayrı tabloda.", "",
        f"Test 1: 5 Ara kuru + B ({d['test']['satir']} satır), doğruluk {sayi(d['test']['dogruluk'], 3)}:", "",
        karisiklik(d["test"]), "",
    ]
    if d.get("ek_test"):
        c = d["ek_test"]
        md += [f"Test 2: C ({c['satir']} satır, hepsi SULA), doğruluk {sayi(c['dogruluk'], 3)}. C, 18 Ara 11:20 "
               "sarkmasından sonra toprak sensörü yeniden oturunca (18 Ara 15:00) başlar; B ile aynı ölçekte olmayabilir.", "",
               karisiklik(c), ""]
    return md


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
    """Her gün sonuna kadarki etiketli veriyle son model: eşik, en yüksek SULA ve B'nin en düşük (NORMAL) toprağı."""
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
        satirlar.append({"gun": gun, "tam": bitis <= son_veri, "esik": r["esik"], "b_min": float(b.min()),
                         "sula_max": r["en_yuksek_sula"]})
    return pd.DataFrame(satirlar)


def esik_grafigi(g):
    fig, ax = plt.subplots(figsize=(8, 4.2))
    x = g["gun"].dt.tz_localize(None)
    for sutun, renk, ad in (("b_min", TURUNCU, "B'nin en düşük toprağı (NORMAL)"), ("esik", MAVI, "Ağacın SULA eşiği"),
                            ("sula_max", CAMGOBEGI, "En yüksek SULA toprağı")):
        ax.plot(x, g[sutun], color=renk, linewidth=2, marker="o", markersize=7,
                markeredgecolor="white", markeredgewidth=2, label=ad)
        ax.annotate(f"{ad}: %{sayi(g[sutun].iloc[-1])}", (x.iloc[-1], g[sutun].iloc[-1]), xytext=(8, 0),
                    textcoords="offset points", va="center", color=YAZI, fontsize=9)
    ax.set_ylim(0, max(30, g["b_min"].max() + 3))
    ax.set_ylabel("Toprak nemi (%)", color=YAZI2)
    ax.xaxis.set_major_formatter(mdates.DateFormatter("%d.%m"))
    ax.xaxis.set_major_locator(mdates.DayLocator())
    eksen_sade(ax)  # iki seri uçlarında adlarıyla yazılı; ayrı açıklama kutusu yok
    ax.set_title("Eşik, en yüksek SULA ile en düşük NORMAL toprağın ortasında (her gün sonuna kadarki veriyle)",
                 loc="left", color=YAZI, fontsize=11)
    ax.margins(x=0.08)
    fig.subplots_adjust(right=0.72)
    fig.savefig(ESIK_PNG, dpi=150, bbox_inches="tight")
    plt.close(fig)


def dongu2_grafigi(v, gunluk, dongu2_bas, sayilmayan):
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

    # Olaylar: sulama, toparlanma, taşınma (yer_degisti notlarından "taşın" geçenler), etiket başlangıcı
    # sayılan sarkmalar (ayar.json > etiket_baslangici_sayilmayan dışındaki ilk_sarkma)
    olaylar = gunluk[(gunluk["zaman"] >= dongu2_bas) & (
        gunluk["olay"].isin(["sulama", "toparlandi"])
        | ((gunluk["olay"] == "yer_degisti") & gunluk["aciklama"].fillna("").str.contains("taşın"))
        | ((gunluk["olay"] == "ilk_sarkma") & ~gunluk["zaman"].isin(sayilmayan)))]
    adlar = {"sulama": "Sulama", "toparlandi": "Toparlandı", "yer_degisti": "Taşınma", "ilk_sarkma": "Sarkma"}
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
    ax.set_title("Döngü 2: toprak nemi (7-11 Ara veri yok, 17-18 Ara geçersiz; sensör 11 ve 18 Ara'da yeniden takıldı)",
                 loc="left", color=YAZI, fontsize=11, pad=34)
    fig.savefig(DONGU_PNG, dpi=150, bbox_inches="tight")
    plt.close(fig)


def edge_impulse_bolumu():
    if not EDGE_JSON.exists():
        return ["## Edge Impulse", "", "Bekleniyor: Edanur'un cevabına göre bu bölüm dolacak ya da çıkacak "
                f"(değerler gelirse `{EDGE_JSON.relative_to(KOK).as_posix()}`'a yazılır).", ""]
    ei = json.loads(EDGE_JSON.read_text(encoding="utf-8"))
    sinif, km = ei["siniflar"], ei["karisiklik"]
    dogru = sum(km[g][i] for i, g in enumerate(sinif))
    toplam = sum(sum(km[g]) for g in sinif)
    if toplam != ei["test_kare"] or round(dogru / toplam, 3) != round(ei["test_dogrulugu"], 3):
        sys.exit(f"edge_impulse.json: karışıklık matrisi ({dogru}/{toplam}) test doğruluğu ve kare sayısıyla uyuşmuyor")
    tablo = pd.DataFrame([{"gerçek \\ tahmin": FOTO_ETIKET[g], **{FOTO_ETIKET[t]: km[g][k] for k, t in enumerate(sinif)},
                           "doğru": f"{km[g][i]}/{sum(km[g])}"} for i, g in enumerate(sinif)])
    solmus_dik = km["solmus"][sinif.index("dik")]
    return [
        "## Edge Impulse (fotoğraftan sarkma sınıfı)", "",
        f"Model {ei['model']}; {ei['egitim_kare']} eğitim, {ei['test_kare']} test karesi. Test günleri eğitimden ayrı "
        f"(ardışık kareler aynı kümeye düşmesin diye): "
        + ", ".join(f"{FOTO_ETIKET[g]} {t}" for g, t in ei["test_gunleri"].items()) + f". Kaynak: {ei['kaynak']}.", "",
        f"Test doğruluğu: **{sayi(dogru / toplam, 3)}** ({dogru}/{toplam}). Satır gerçek, sütun tahmin:", "",
        md_tablo(tablo), "",
        *([f"- {solmus_dik} solmuş kare dik sanıldı: sulanması gereken bitki dik görünüyor, en tehlikeli yöndeki hata."]
          if solmus_dik else []),
        "",
    ]


def sinirlamalar(rj, aj, v):
    mae = rj["toprak_tahmini"]["mae"]
    tt = rj["toprak_tahmini"]
    reg, deg = mae["regresyon"]["test_mae"], mae["degismez"]["test_mae"]
    pencere = rj["kalan_saat"]["pencere_saat"]
    egim = mae[f"egim_uzatma_{pencere}sa"]
    egim_ad = [k for k in mae if k.startswith("egim_uzatma_")]
    egitimde_en_iyi = min(egim_ad, key=lambda k: mae[k]["egitim_mae"]) == f"egim_uzatma_{pencere}sa"
    regresyon = (f"regresyon \"değişmez\" tahminini az farkla geçti (test MAE {sayi(reg, 3)} ve {sayi(deg, 3)})"
                 if reg < deg else
                 f"regresyon \"değişmez\" tahminini geçemedi (test MAE {sayi(reg, 3)} ve {sayi(deg, 3)})")
    egitim_son = pd.Timestamp(tt["bolme"]["bolme_ani"]) - pd.Timedelta(hours=tt["ufuk_saat"])
    b = v[v["parca"] == "B"]
    isitici_egitimde = int(((b["zaman"] < egitim_son) & (b["isitici"] == 1)).sum())
    isitici = (f"regresyonun eğitim döneminde ısıtıcı hiç açık değildi (katsayısı {sayi(tt['katsayilar']['isitici'], 2)})"
               if isitici_egitimde == 0 else
               f"regresyonun eğitim döneminde ısıtıcı yalnız {isitici_egitimde} ölçümde açıktı (13 Ara akşamı); "
               f"katsayısı ({sayi(tt['katsayilar']['isitici'], 2)}) bu az veriye dayanır")
    d, s = aj["degerlendirme_modeli"], aj["son_model"]
    c = v[v["parca"] == "C"].sort_values("zaman")
    md = [
        "## Sınırlamalar", "",
        "- İki sarkma olayı var: Döngü 1 (sarkmadan önceki saatlerin verisi yok) ve 18 Ara 11:20 (C). 12 Ara 00:45 "
        "sarkması taşınma günü olduğu için etiket başlangıcı sayılmadı.",
        "- Döngü 2'de 7 Ara 18:26 – 11 Ara 19:56 arası 4 günlük boşluk var (T420 interneti paylaşmadı).",
        "- 11 Ara'da düzenek taşındı ve toprak sensörü yeniden takıldı: A ve B'nin toprak yüzdeleri aynı ölçekte değil.",
    ]
    if len(c):
        md.append(
            f"- **Ölçek kırığı (17-18 Ara):** bitki 17 Ara 21:55'te mutfağa taşındı, toprak sensörünün kablosu ayrıktı; "
            f"18 Ara 10:33'te takıldı, değer %90'dan inerek ~15:00'te oturdu (17 Ara 21:55 – 18 Ara 15:00 dışlandı). "
            f"Taşınmadan önce B %{sayi(b.sort_values('zaman')['toprak_yuzde'].iloc[-1])}, oturduktan sonra C "
            f"%{sayi(c['toprak_yuzde'].iloc[0])} gösterdi; C'nin toprak yüzdeleri B ile aynı ölçekte olmayabilir. "
            f"Son modelin eşiği (%{sayi(s['sula_esigi_toprak_yuzde'], 2)}) C'nin en yüksek SULA "
            f"(%{sayi(s['egitimde_en_yuksek_sula'])}) ve B'nin en düşük NORMAL (%{sayi(s['egitimde_en_dusuk_normal'])}) "
            "toprağı arasındaki boşluğun ortasıdır; bu boşluğun bir kısmı ölçek kırığından gelebilir. C değerlendirme "
            "modelinin testinde bu yüzden ayrı tabloda.")
    md += [
        f"- 13 Ara'dan itibaren ısıtıcı, 16 Ara'da lamba da kullanıldı (açık saatleri günlükte); {isitici}. "
        f"Toprak nemi tahmininde (yalnız B) {regresyon}.",
        *([f"- Testte \"değişmez\" tahmini, kalan saatin yöntemi olan {pencere} saatlik eğim uzatmadan da iyi "
           f"(test MAE {sayi(deg, 3)} ve {sayi(egim['test_mae'], 3)})."
           + (" B'nin test dönemi kayınca sıralama değişti: veri 16 Ara'ya kadarken (T7) 48 saatlik eğim uzatma "
              "test MAE 0,77 ile en iyiydi, şimdi \"değişmez\" en iyi. Bu veriyle hiçbir yöntem \"değişmez\"i "
              "tutarlı biçimde geçmiyor."
              if all(deg <= m["test_mae"] for m in mae.values()) else "")]
          if deg < egim["test_mae"] else []),
        f"- Değerlendirme modelinin toprak eşiği (%{sayi(d['sula_esigi_toprak_yuzde'], 2)}) en yüksek SULA "
        f"(%{sayi(d['egitimde_en_yuksek_sula'])}) ile en düşük NORMAL (%{sayi(d['egitimde_en_dusuk_normal'])}) toprak "
        "arasındaki boşluğun ortasıdır; o aralıkta veri yok. Test başarısı bu yüzden yüksek çıkar ve eşiğin doğruluğunu "
        "göstermez.",
        "- Not: günlükte 1 Ara 14:29'da toprak ~%7 iken bitki dikti, sarkma birkaç saat sonra geldi (eğitim verisi değil; "
        "sensör sonradan yeniden takıldı).",
        f"- Kalan saat penceresi ({pencere} saat) B'nin testinde seçildi; eğitimde "
        + ("de sıralama aynı" if egitimde_en_iyi else "sıralama farklı")
        + f" ({pencere} saatin dolu olduğu {egim['egitim_satir']} eğitim satırı).", "",
    ]
    return md


def main():
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    sys.stderr.reconfigure(encoding="utf-8", errors="replace")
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
    sayilmayan = [pd.Timestamp(e["zaman"]).tz_convert(TR) for e in ayar["etiket_baslangici_sayilmayan"]]
    dongu2_grafigi(v, gunluk, dongu2_bas, sayilmayan)

    esik_tablo = pd.DataFrame({
        "gün sonu": g["gun"].dt.strftime("%d.%m") + g["tam"].map({True: "", False: " (gün bitmedi)"}),
        "ağacın eşiği": g["esik"].map(lambda x: f"%{sayi(x, 2)}"),
        "en yüksek SULA toprağı": g["sula_max"].map(lambda x: f"%{sayi(x)}"),
        "B'nin en düşük toprağı (NORMAL)": g["b_min"].map(lambda x: f"%{sayi(x)}"),
    })

    md = [
        "# Sonuç özeti", "",
        f"Üretim: {datetime.now(TR).isoformat(timespec='seconds')}. Veri: {veri_son.isoformat()}'a kadar. "
        "Komut: `python ml/sonuclar.py` (önce veri_indir, veri_hazirla, karar_agaci, regresyon).", "",
        *([("> " + u) for u in uyarilar] + [""] if uyarilar else []),
        *envanter_bolumu(v),
        *mae_bolumu(rj),
        *agac_bolumu(aj),
        "## Eşiğin günlere göre değişimi", "",
        "Her gün sonuna kadarki etiketli veriyle son model yeniden eğitildi. Eşik, o güne kadarki en yüksek SULA "
        "toprağı ile B'nin en düşük (NORMAL) toprağı arasındaki boşluğun ortasıdır. 17 Ara'ya kadar en yüksek SULA "
        "Döngü 1'in %0'ıdır; 18 Ara'dan itibaren C girer ve eşik yükselir (C'nin ölçeği için Sınırlamalar).", "",
        md_tablo(esik_tablo), "",
        f"![Eşiğin günlük değişimi](cikti/{ESIK_PNG.name})", "",
        *kart_bolumu(v),
        "## Döngü 2'nin toprak nemi", "",
        f"![Döngü 2 toprak nemi](cikti/{DONGU_PNG.name})", "",
        *edge_impulse_bolumu(),
        *sinirlamalar(rj, aj, v),
    ]
    CIKTI_MD.write_text("\n".join(md) + "\n", encoding="utf-8")
    print(f"\n{CIKTI_MD.relative_to(KOK).as_posix()}, {ESIK_PNG.relative_to(KOK).as_posix()}, "
          f"{DONGU_PNG.relative_to(KOK).as_posix()} yazıldı")
    print(esik_tablo.to_string(index=False))


if __name__ == "__main__":
    main()
