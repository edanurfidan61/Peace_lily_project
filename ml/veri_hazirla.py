"""ThingSpeak ve Supabase ölçümlerini tek tabloda birleştirir, nem_egimi'yi yeniden hesaplar ve
karar etiketini (SULA / NORMAL) ekler. Aralıklar, dışlananlar ve gerekçeleri ml/ayar.json'da.

Girdi:  data/raw/thingspeak.csv, data/raw/olcumler.csv (tools/veri_indir.py), data/gozlem_gunlugu.csv
Çıktı:  data/islenmis/veri.csv

Sütunlar: zaman (+03), kaynak, toprak_yuzde, hava_sicaklik, hava_nem, isik_yuzde, vpd_kpa, nem_egimi,
durum (kartın gönderdiği), isitici, lamba, fan (0/1, bilinmiyorsa boş), parca, bolum, karar.
bolum: egitim, test ya da ek_test (C; değerlendirme modelinin ayrı test tablosu, son modele girer).
Geçersiz ölçümler ve demo satırları tabloda yoktur. Etiket dışı satırlar (ör. 5 Ara sulamadan
toparlanmaya kadar) tabloda kalır, karar'ı boştur; nem_egimi hesabında kullanılırlar.

Kullanım: python ml/veri_hazirla.py
"""

import json
import re
import sys
from datetime import timedelta, timezone
from pathlib import Path

import numpy as np
import pandas as pd

KOK = Path(__file__).resolve().parent.parent
HAM = KOK / "data" / "raw"
GUNLUK = KOK / "data" / "gozlem_gunlugu.csv"
AYAR = Path(__file__).resolve().parent / "ayar.json"
CIKTI = KOK / "data" / "islenmis" / "veri.csv"
TR = timezone(timedelta(hours=3))
DAKIKA = pd.Timedelta(minutes=1)

OLCUMLER = ["toprak_yuzde", "hava_sicaklik", "hava_nem", "isik_yuzde", "vpd_kpa", "durum"]
HAVA = ["hava_sicaklik", "hava_nem", "vpd_kpa"]
AGAC_GIRDILERI = ["toprak_yuzde", "nem_egimi", "vpd_kpa", "isik_yuzde"]  # T8, Alınan kararlar 15 Aralık
# Ortama müdahale eden cihazlar: sütun adı -> günlükteki notun başı ("<Ad> açıldı" / "<Ad> kapatıldı")
CIHAZLAR = {"isitici": "Isıtıcı", "lamba": "Lamba", "fan": "Fan"}


def zamana(seri):
    return pd.to_datetime(seri, utc=True, format="ISO8601").dt.tz_convert(TR)


def an(s):
    return pd.Timestamp(s).tz_convert(TR)


def kisa(t):
    return t.strftime("%d.%m %H:%M") if pd.notna(t) else "-"


def aralikta(z, a):
    """ayar.json'daki bir aralık: 'bas' dakikası dahil; 'bit_dahil' ise 'bit' dakikası da dahil."""
    m = z >= an(a["bas"])
    if a.get("bit"):
        m &= z < an(a["bit"]) + (DAKIKA if a.get("bit_dahil") else pd.Timedelta(0))
    return m


def olcumleri_birlestir(ayar):
    ts = pd.read_csv(HAM / "thingspeak.csv")
    sb = pd.read_csv(HAM / "olcumler.csv")
    demo = sb["demo"].astype(str).str.lower().isin(["true", "1"])
    print(f"Kaynaklar: thingspeak {len(ts)}, supabase {len(sb)} satır; demo=true {int(demo.sum())} satır çıkarıldı")
    sb = sb[~demo]

    ts = ts.assign(kaynak="thingspeak", zaman=zamana(ts["zaman"]))[["zaman", "kaynak", *OLCUMLER]]
    sb = sb.assign(kaynak="supabase", zaman=zamana(sb["zaman"]))[["zaman", "kaynak", *OLCUMLER]]
    ts = ts.sort_values("zaman").reset_index(drop=True)
    sb = sb.sort_values("zaman").reset_index(drop=True)

    # Aynı gönderim: Supabase satırına en yakın ThingSpeak satırı ayni_gonderim_sn içindeyse
    # bir kez sayılır. Supabase satırı kalır (iki kaynak aynı ölçümü taşır).
    es = pd.merge_asof(
        sb[["zaman"]].assign(sb_i=sb.index),
        ts[["zaman"]].assign(ts_i=ts.index),
        on="zaman", direction="nearest", tolerance=pd.Timedelta(seconds=ayar["ayni_gonderim_sn"]),
    ).dropna(subset=["ts_i"])
    es["ts_i"] = es["ts_i"].astype(int)
    if es["ts_i"].duplicated().any():
        print(f"Uyarı: {int(es['ts_i'].duplicated().sum())} ThingSpeak satırı birden fazla Supabase satırına yakın")
    es = es.drop_duplicates("ts_i")

    a = sb.loc[es["sb_i"], OLCUMLER].to_numpy(dtype=float)
    b = ts.loc[es["ts_i"], OLCUMLER].to_numpy(dtype=float)
    farkli = ~((np.abs(a - b) <= 0.06) | (np.isnan(a) & np.isnan(b))).all(axis=1)
    print(f"Aynı gönderim: {len(es)} çift bir kez sayıldı (Supabase satırı kaldı); değeri farklı çift: {int(farkli.sum())}")

    d = pd.concat([sb, ts.drop(index=es["ts_i"])], ignore_index=True)
    return d.sort_values("zaman", kind="stable").reset_index(drop=True)


def nem_egimi(d, pencere_saat, en_az_saat):
    """Kartla aynı tanım: (t - pencere, t] içindeki toprak_yuzde'ye en küçük kareler eğimi, %/saat.
    Pencerenin ilk ölçümüyle t arası en_az_saat'ten azsa boş. Gerçek zamanlar kullanılır."""
    t = ((d["zaman"] - d["zaman"].iloc[0]).dt.total_seconds() / 3600).to_numpy()
    gecerli = d["toprak_yuzde"].notna().to_numpy()
    tv, yv = t[gecerli], d["toprak_yuzde"].to_numpy(dtype=float)[gecerli]
    sonuc = np.full(len(d), np.nan)
    for i, ti in enumerate(t):
        lo = np.searchsorted(tv, ti - pencere_saat, side="right")
        hi = np.searchsorted(tv, ti, side="right")
        x, y = tv[lo:hi], yv[lo:hi]
        if len(x) < 2 or ti - x[0] < en_az_saat:
            continue
        xm = x - x.mean()
        payda = (xm**2).sum()
        if payda > 0:
            sonuc[i] = (xm * (y - y.mean())).sum() / payda
    return sonuc


def cihaz(z, gunluk, ad):
    """Günlükteki '<ad> açıldı' / '<ad> kapatıldı' notlarından 0/1 (ör. 'Isıtıcı açıldı, kademe 2').
    Kapanışı yazılmamış açılıştan sonrası bilinmiyor (boş)."""
    desen = re.compile(rf"^{ad} (açıldı|kapatıldı)")
    olaylar = gunluk[(gunluk["olay"] == "not") & gunluk["aciklama"].fillna("").str.match(desen)]
    araliklar, acik = [], None
    for _, r in olaylar.sort_values("zaman").iterrows():
        if r["aciklama"].startswith(f"{ad} açıldı"):
            acik = r["zaman"] if acik is None else acik
        elif acik is not None:
            araliklar.append((acik, r["zaman"]))
            acik = None
        else:
            print(f"Uyarı: {kisa(r['zaman'])} '{ad} kapatıldı' öncesinde açılış yok")
    s = pd.Series(0.0, index=z.index)
    for bas, bit in araliklar:
        s[(z >= bas) & (z < bit)] = 1.0
    if acik is not None:
        s[z >= acik] = np.nan
    metin = ", ".join(f"{kisa(b)}-{kisa(e)[-5:]}" for b, e in araliklar)
    if acik is not None:
        metin += f", {kisa(acik)}-? (kapanış günlükte yok, sonrası boş)"
    print(f"{ad}: {metin or 'yok'}")
    return s


def gunlugu_denetle(ayar, gunluk):
    for p in ayar["parcalar"]:
        for uc in ["bas", "bit"]:
            olay = p.get(f"{uc}_olayi")
            if not olay:
                continue
            t = an(p[uc])
            if not ((gunluk["olay"] == olay) & (gunluk["zaman"] == t)).any():
                sys.exit(f"ayar.json: {p['ad']} {uc} {t} günlükte '{olay}' olayıyla eşleşmiyor")
            print(f"Günlük: {p['ad']} {uc} {kisa(t)} = '{olay}' olayı, uyumlu")

    # Kendi sarkma olayına dayanan parça (C): olay günlükte ilk_sarkma olarak olmalı
    parca_sarkma = {}
    for p in ayar["parcalar"]:
        if p.get("sarkma_olayi"):
            t = an(p["sarkma_olayi"])
            if not ((gunluk["olay"] == "ilk_sarkma") & (gunluk["zaman"] == t)).any():
                sys.exit(f"ayar.json: {p['ad']} sarkma_olayi {t} günlükte 'ilk_sarkma' olayıyla eşleşmiyor")
            parca_sarkma[t] = p["ad"]
        # Sona kadar açık bir SULA parçasında sulama olduysa parça sulamada bitmeli
        if p["karar"] == "SULA" and p["bit"] is None:
            s = gunluk.loc[(gunluk["olay"] == "sulama") & (gunluk["zaman"] >= an(p["bas"])), "zaman"]
            if len(s):
                sys.exit(f"ayar.json: {p['ad']} (SULA) sona kadar açık ama günlükte {kisa(s.min())} sulama var; "
                         f"{p['ad']}'nin bit'i sulama olmalı")

    b_bas = an(next(p for p in ayar["parcalar"] if p["ad"] == "B")["bas"])
    sayilmayan = [an(e["zaman"]) for e in ayar["etiket_baslangici_sayilmayan"]]
    b_sarkma = an(ayar["b_sarkma"]) if ayar.get("b_sarkma") else None
    for z in gunluk.loc[(gunluk["olay"] == "ilk_sarkma") & (gunluk["zaman"] >= b_bas), "zaman"]:
        if any(z == s for s in sayilmayan):
            print(f"Günlük: {kisa(z)} ilk_sarkma etiket başlangıcı sayılmadı (ayar.json)")
        elif b_sarkma is not None and z == b_sarkma:
            print(f"Günlük: {kisa(z)} ilk_sarkma B'de SULA başlangıcı (ayar.json b_sarkma)")
        elif z in parca_sarkma:
            print(f"Günlük: {kisa(z)} ilk_sarkma {parca_sarkma[z]} parçasının dayanağı (ayar.json sarkma_olayi)")
        else:
            print(f"UYARI: günlükte B'de yeni ilk_sarkma {kisa(z)}. Fotoğrafla doğrulanırsa ayar.json "
                  f"b_sarkma'ya, doğrulanmazsa etiket_baslangici_sayilmayan'a girilmeli")


def etiketle(d, ayar, gunluk):
    for s in ["parca", "bolum", "karar"]:
        d[s] = None
    for p in ayar["parcalar"]:
        m = aralikta(d["zaman"], p)
        d.loc[m, ["parca", "bolum", "karar"]] = [p["ad"], p["bolum"], p["karar"]]

    b_bas = an(next(p for p in ayar["parcalar"] if p["ad"] == "B")["bas"])
    b = d["parca"] == "B"
    sulamalar = gunluk.loc[(gunluk["olay"] == "sulama") & (gunluk["zaman"] >= b_bas), "zaman"].sort_values()

    # B'de fotoğrafla doğrulanan sarkmadan sonraki sulamaya kadar SULA
    if ayar.get("b_sarkma"):
        s = an(ayar["b_sarkma"])
        sonraki = sulamalar[sulamalar > s]
        m = b & (d["zaman"] >= s)
        if len(sonraki):
            m &= d["zaman"] < sonraki.iloc[0]
        d.loc[m, "karar"] = "SULA"
        print(f"B sarkması {kisa(s)}: {int(m.sum())} satır SULA")

    # B'de sulanırsa sulamadan toparlanmaya kadar etiket dışı (5 Ara'daki gibi), sonrası NORMAL
    for s in sulamalar:
        top = gunluk.loc[(gunluk["olay"] == "toparlandi") & (gunluk["zaman"] > s), "zaman"]
        m = b & (d["zaman"] >= s)
        if len(top):
            m &= d["zaman"] < top.min()
        d.loc[m, "karar"] = None
        print(f"B'de sulama {kisa(s)}: {int(m.sum())} satır etiket dışı ({'toparlanmaya kadar' if len(top) else 'toparlanma yok, sona kadar'})")
    return d


def main():
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    ayar = json.loads(AYAR.read_text(encoding="utf-8"))
    gunluk = pd.read_csv(GUNLUK)
    gunluk["zaman"] = zamana(gunluk["zaman"])

    d = olcumleri_birlestir(ayar)

    for g in ayar["gecersiz_araliklar"]:
        m = aralikta(d["zaman"], g)
        print(f"Geçersiz: {kisa(an(g['bas']))} - {kisa(an(g['bit']))} ({g['kaynak']}): {int(m.sum())} satır çıkarıldı")
        d = d[~m].reset_index(drop=True)

    sifir = (d["hava_sicaklik"] == 0) & (d["hava_nem"] == 0)
    d.loc[sifir, HAVA] = np.nan
    print(f"DHT 0 °C / %0: {int(sifir.sum())} satırda hava ve VPD boşaltıldı ({', '.join(kisa(t) for t in d.loc[sifir, 'zaman'])})")

    ne = ayar["nem_egimi"]
    d["nem_egimi"] = nem_egimi(d, ne["pencere_saat"], ne["en_az_saat"])
    for sutun, ad in CIHAZLAR.items():
        d[sutun] = cihaz(d["zaman"], gunluk, ad)

    gunlugu_denetle(ayar, gunluk)
    d = etiketle(d, ayar, gunluk)

    # Etiket dışı satırlar
    disi = d["karar"].isna()
    for e in ayar["etiket_disi_araliklar"]:
        m = disi & aralikta(d["zaman"], e)
        print(f"Etiket dışı {kisa(an(e['bas']))} - {kisa(an(e['bit']))}: {int(m.sum())} satır ({e['gerekce'].split(':')[0]})")
        disi &= ~m
    if disi.any():
        print(f"Etiket dışı, parça dışında kalan: {int(disi.sum())} satır ({kisa(d.loc[disi, 'zaman'].min())} .. {kisa(d.loc[disi, 'zaman'].max())})")

    # Parça özeti
    e = d[d["karar"].notna()].copy()
    e["agac_girdisi_tam"] = e[AGAC_GIRDILERI].notna().all(axis=1)
    ozet = e.groupby(["parca", "bolum", "karar"], sort=False).agg(
        satir=("zaman", "size"),
        ilk=("zaman", "min"),
        son=("zaman", "max"),
        nem_egimi_bos=("nem_egimi", lambda s: int(s.isna().sum())),
        vpd_bos=("vpd_kpa", lambda s: int(s.isna().sum())),
        agac_girdisi_tam=("agac_girdisi_tam", "sum"),
    ).reset_index()
    ozet["ilk"] = ozet["ilk"].map(kisa)
    ozet["son"] = ozet["son"].map(kisa)
    print("\n" + ozet.to_string(index=False))

    CIKTI.parent.mkdir(parents=True, exist_ok=True)
    cikti = d[["zaman", "kaynak", *OLCUMLER[:-1], "nem_egimi", "durum", *CIHAZLAR, "parca", "bolum", "karar"]].copy()
    cikti["zaman"] = cikti["zaman"].map(lambda t: t.isoformat(timespec="seconds"))
    cikti["nem_egimi"] = cikti["nem_egimi"].round(4)
    for s in ["durum", *CIHAZLAR]:
        cikti[s] = cikti[s].astype("Int64")
    cikti.to_csv(CIKTI, index=False, encoding="utf-8")
    print(f"\n{CIKTI.relative_to(KOK).as_posix()}: {len(cikti)} satır, etiketli {int(d['karar'].notna().sum())}")


if __name__ == "__main__":
    main()
