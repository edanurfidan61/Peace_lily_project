"""data/raw/'daki CSV'lerden saat saat veri var/yok tablosu ve boşluk listesi çıkarır.

Önce: python tools/veri_indir.py

Kaynaklar: thingspeak, supabase_olcum, supabase_foto, sd_foto. demo=true satırlar ve 0 baytlık SD
dosyaları sayılmaz. Fotoğrafların zamanı dosya adından (çekim anı) alınır.

Çıktılar:
  data/raw/envanter.csv    her saat (+03) için kaynak başına kayıt sayısı; 0 = o saatte veri yok
  data/raw/bosluklar.csv   iki ardışık kayıt arası, kaynağın olağan aralığının --kat katından uzunsa boşluk

Olağan aralık koda sabit yazılmaz: her kaydın çevresindeki ardışık aralıkların medyanıdır, çekim ya da
gönderim düzeni değişince (kamera gece 30 dk, gündüz 10 dk) ona uyar. Özetteki aralik_dk tüm kaynağın medyanıdır.

Kullanım:
  python tools/veri_envanteri.py
  python tools/veri_envanteri.py --kat 1.5 --uzun 1
"""

import argparse
import re
import sys
from datetime import timedelta, timezone
from pathlib import Path

import pandas as pd

KOK = Path(__file__).resolve().parent.parent
HAM = KOK / "data" / "raw"
TR = timezone(timedelta(hours=3))
KARE_ADI = re.compile(r"(\d{4}-\d{2}-\d{2})_(\d{2})-(\d{2})")
PENCERE = 7  # olağan aralık için kaydın çevresinde bakılan aralık sayısı


def zamana(seri):
    return pd.to_datetime(seri, utc=True, format="ISO8601").dt.tz_convert(TR)


def kare_zamani(yollar):
    p = yollar.astype(str).str.extract(KARE_ADI)
    return zamana(p[0] + "T" + p[1] + ":" + p[2] + ":00+03:00")


def demo_disi(df, ad):
    if "demo" not in df:
        return df
    demo = df["demo"].astype(str).str.lower().isin(["true", "1"])
    if demo.any():
        print(f"{ad}: {int(demo.sum())} demo satırı sayılmadı")
    return df[~demo]


def oku(ad):
    yol = HAM / ad
    if not yol.exists():
        print(f"{ad} yok, atlandı (önce tools/veri_indir.py)")
        return None
    try:
        return pd.read_csv(yol)
    except pd.errors.EmptyDataError:
        print(f"{ad} boş, atlandı")
        return None


def kaynaklari_oku():
    k = {}
    if (df := oku("thingspeak.csv")) is not None:
        k["thingspeak"] = zamana(df["zaman"])
    if (df := oku("olcumler.csv")) is not None:
        k["supabase_olcum"] = zamana(demo_disi(df, "olcumler")["zaman"])
    if (df := oku("fotograflar.csv")) is not None:
        k["supabase_foto"] = kare_zamani(demo_disi(df, "fotograflar")["dosya_yolu"])
    if (df := oku("sd_kareler.csv")) is not None:
        bos = df["boyut_bayt"] == 0  # yazılamamış kare (ör. 7 Ara 22:29), kare sayılmaz
        if bos.any():
            print(f"sd_kareler: 0 baytlık {int(bos.sum())} dosya sayılmadı")
        k["sd_foto"] = zamana(df.loc[~bos, "zaman"])

    temiz = {}
    for ad, z in k.items():
        if okunamayan := int(z.isna().sum()):
            print(f"{ad}: zamanı okunamayan {okunamayan} satır atlandı")
        z = z.dropna().sort_values().reset_index(drop=True)
        if len(z):
            temiz[ad] = z
    return temiz


def bosluklari_bul(z, kat):
    """Olağan aralık her kayıt için çevresindeki PENCERE aralığın medyanıdır; böylece çekim düzeni
    değişince (ör. kamera gece 30 dk, gündüz 10 dk) planlı aralıklar boşluk sayılmaz."""
    fark = z.diff()
    dk = fark.dt.total_seconds() / 60
    olagan = dk.rolling(PENCERE, center=True, min_periods=1).median()
    bos = dk > olagan * kat
    b = pd.DataFrame({
        "baslangic": z.shift(1)[bos].reset_index(drop=True),
        "bitis": z[bos].reset_index(drop=True),
        "sure_saat": (dk[bos] / 60).round(2).reset_index(drop=True),
        "olagan_dk": olagan[bos].round(1).reset_index(drop=True),
    })
    return fark.median(), b


def saatlik_tablo(k):
    bas = min(z.iloc[0] for z in k.values()).floor("h")
    bit = max(z.iloc[-1] for z in k.values()).floor("h")
    saatler = pd.date_range(bas, bit, freq="h")
    tablo = pd.DataFrame(index=saatler)
    for ad, z in k.items():
        tablo[ad] = z.dt.floor("h").value_counts().reindex(saatler, fill_value=0).astype(int)
    tablo.index = [t.isoformat(timespec="minutes") for t in tablo.index]
    tablo.index.name = "saat"
    return tablo


def kisa(t):
    return t.strftime("%d.%m %H:%M")


def main():
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    ap = argparse.ArgumentParser(description="Saat saat veri envanteri ve boşluk listesi")
    ap.add_argument("--kat", type=float, default=1.5, help="olağan aralığın kaç katından uzun ara boşluk sayılır")
    ap.add_argument("--uzun", type=float, default=1.0, help="ekranda tek tek listelenecek en kısa boşluk (saat)")
    a = ap.parse_args()

    k = kaynaklari_oku()
    if not k:
        sys.exit("Okunacak veri yok. Önce: python tools/veri_indir.py")

    tablo = saatlik_tablo(k)
    tablo.to_csv(HAM / "envanter.csv", encoding="utf-8")

    ozet, hepsi = [], []
    for ad, z in k.items():
        aralik, b = bosluklari_bul(z, a.kat)
        saat = z.dt.floor("h")
        toplam_saat = int((saat.iloc[-1] - saat.iloc[0]) / pd.Timedelta(hours=1)) + 1
        ozet.append({
            "kaynak": ad,
            "kayit": len(z),
            "ilk": kisa(z.iloc[0]),
            "son": kisa(z.iloc[-1]),
            "aralik_dk": round(aralik.total_seconds() / 60, 1),
            "bosluk": len(b),
            "bosluk_saat": round(b["sure_saat"].sum(), 1),
            "veri_olan_saat": f"{saat.nunique()}/{toplam_saat}",
        })
        b.insert(0, "kaynak", ad)
        hepsi.append(b)

    bosluklar = pd.concat(hepsi, ignore_index=True)
    disari = bosluklar.copy()
    for s in ["baslangic", "bitis"]:
        disari[s] = disari[s].map(lambda t: t.isoformat(timespec="seconds"))
    disari.to_csv(HAM / "bosluklar.csv", index=False, encoding="utf-8")

    print(f"\nenvanter.csv: {len(tablo)} saat ({tablo.index[0]} .. {tablo.index[-1]})")
    print(f"bosluklar.csv: {len(bosluklar)} boşluk (olağan aralığın {a.kat} katından uzun)\n")
    print(pd.DataFrame(ozet).to_string(index=False))

    print(f"\n{a.uzun} saatten uzun boşluklar:")
    for _, r in bosluklar[bosluklar["sure_saat"] >= a.uzun].iterrows():
        print(f"  {r['kaynak']:<15} {kisa(r['baslangic'])} -> {kisa(r['bitis'])}  ({r['sure_saat']:.1f} sa)")

    # Kısa boşluklar: ilk eksik kaydın dakikası (ör. kamerada saat başı karesi eksikse :00)
    print(f"\n{a.uzun} saatten kısa boşluklar, ilk eksik kaydın dakikası (en sık 3):")
    for ad in k:
        kisalar = bosluklar[(bosluklar["kaynak"] == ad) & (bosluklar["sure_saat"] < a.uzun)]
        if kisalar.empty:
            continue
        ilk_eksik = kisalar["baslangic"] + pd.to_timedelta(kisalar["olagan_dk"], unit="min")
        dk = ilk_eksik.dt.strftime(":%M").value_counts().head(3)
        sik = ", ".join(f"{d} ({n})" for d, n in dk.items())
        print(f"  {ad:<15} {len(kisalar)} boşluk; {sik}")


if __name__ == "__main__":
    main()
