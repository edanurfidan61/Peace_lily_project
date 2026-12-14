"""Supabase ve ThingSpeak verisini indirip data/raw/'a CSV olarak yazar, SD kopyasındaki kareleri listeler.

Çıktılar (hepsi data/raw/, zamanlar +03):
  olcumler.csv, fotograflar.csv, gozlemler.csv   Supabase tabloları, tüm sütunlar, demo satırları dahil
  thingspeak.csv                                  ThingSpeak kanalındaki tüm kayıtlar
  sd_kareler.csv                                  data/raw/sd/ altındaki kareler (dosya adından zaman ve aydınlatma)

Supabase'e hiçbir şey yazmaz; fotoğraf dosyalarını indirmez (ML ve timelapse SD kopyasını kullanır).
SD kopyası (Drive) data/raw/sd/'ye elle konur. URL ve publishable (anon) anahtar .env'den okunur
(.env.example). Okuma RLS'e tabidir: anon'un select izni olmayan satırlar hata vermeden gelmez.

Kullanım:
  python tools/veri_indir.py
  python tools/veri_indir.py --sadece thingspeak sd     # Supabase anahtarı olmadan
"""

import argparse
import os
import re
import sys
from datetime import timedelta, timezone
from pathlib import Path

import pandas as pd
import requests
from dotenv import load_dotenv

KOK = Path(__file__).resolve().parent.parent
HAM = KOK / "data" / "raw"
SD = HAM / "sd"
TR = timezone(timedelta(hours=3))  # kartlar NTP ile +03

SUPABASE_TABLOLARI = ["olcumler", "fotograflar", "gozlemler"]
SUPABASE_SAYFA = 1000  # bir istekte istenen satır; boş sayfa gelene kadar devam edilir

# backend/README.md'deki alan sırası. 5 ve 6 (yaprak sıcaklığı, ΔT) kullanılmaz.
THINGSPEAK_ALANLARI = {
    "field1": "toprak_yuzde",
    "field2": "hava_sicaklik",
    "field3": "hava_nem",
    "field4": "isik_yuzde",
    "field7": "vpd_kpa",
    "field8": "durum",
}
THINGSPEAK_EN_COK = 8000  # ThingSpeak'in bir istekte döndürdüğü en çok kayıt

ZAMAN_DESENI = re.compile(r"^\d{4}-\d{2}-\d{2}[T ]\d{2}:\d{2}(:\d{2}(\.\d+)?)?(Z|[+-]\d{2}(:?\d{2})?)$")
SD_ADI = re.compile(r"^(\d{4}-\d{2}-\d{2})_(\d{2})-(\d{2})(_gece)?\.jpg$", re.IGNORECASE)


def iso(t):
    return t.isoformat(timespec="seconds") if pd.notna(t) else None


def uc_saate(df):
    """timestamptz sütunlarını (Supabase UTC döndürür) +03'e çevirir."""
    for s in df.columns:
        dolu = df[s].dropna()
        if dolu.empty or not dolu.map(lambda v: isinstance(v, str) and ZAMAN_DESENI.match(v) is not None).all():
            continue
        df[s] = pd.to_datetime(df[s], utc=True, format="ISO8601").dt.tz_convert(TR).map(iso)
    return df


def supabase_basliklari(anahtar):
    b = {"apikey": anahtar}
    if anahtar.startswith("eyJ"):  # eski JWT biçimli anon anahtarı; yeni sb_publishable_ sadece apikey ile gider
        b["Authorization"] = f"Bearer {anahtar}"
    return b


def supabase_tablo(url, anahtar, tablo):
    satirlar = []
    while True:
        y = requests.get(
            f"{url}/rest/v1/{tablo}",
            params={"select": "*", "order": "id.asc", "limit": SUPABASE_SAYFA, "offset": len(satirlar)},
            headers=supabase_basliklari(anahtar),
            timeout=30,
        )
        if not y.ok:
            sys.exit(f"Supabase {tablo}: HTTP {y.status_code} {y.text[:300]}")
        sayfa = y.json()
        if not sayfa:
            break
        satirlar.extend(sayfa)
    return uc_saate(pd.DataFrame(satirlar))


def thingspeak(kanal):
    kayitlar, bitis, kanal_bilgisi = [], None, {}
    while True:
        p = {"results": THINGSPEAK_EN_COK}
        if bitis:
            p["end"] = bitis
        y = requests.get(f"https://api.thingspeak.com/channels/{kanal}/feeds.json", params=p, timeout=60)
        veri = y.json() if y.ok else None
        if not isinstance(veri, dict):
            sys.exit(f"ThingSpeak kanal {kanal} okunamadı: HTTP {y.status_code} {y.text[:200]}")
        kanal_bilgisi = veri.get("channel", {})
        sayfa = veri.get("feeds") or []
        kayitlar = sayfa + kayitlar  # eski kayıtlar başa
        if len(sayfa) < THINGSPEAK_EN_COK:
            break
        # Daha eskisi var: bu sayfanın ilk kaydından 1 sn öncesine kadar iste (UTC)
        bitis = (pd.Timestamp(sayfa[0]["created_at"]) - pd.Timedelta(seconds=1)).tz_convert("UTC").strftime("%Y-%m-%d %H:%M:%S")

    for alan, ad in THINGSPEAK_ALANLARI.items():
        if kanal_bilgisi.get(alan) != ad:
            print(f"Uyarı: ThingSpeak {alan} kanalda '{kanal_bilgisi.get(alan)}', beklenen '{ad}'")

    df = pd.DataFrame(kayitlar)
    if df.empty:
        return pd.DataFrame(columns=["entry_id", "zaman", *THINGSPEAK_ALANLARI.values()])
    df = df.drop_duplicates("entry_id").sort_values("entry_id").rename(columns=THINGSPEAK_ALANLARI)
    df["zaman"] = pd.to_datetime(df["created_at"], utc=True).dt.tz_convert(TR).map(iso)
    for ad in THINGSPEAK_ALANLARI.values():
        df[ad] = pd.to_numeric(df[ad]) if ad in df else pd.NA
    df["durum"] = df["durum"].astype("Int64")
    return df[["entry_id", "zaman", *THINGSPEAK_ALANLARI.values()]]


def sd_kareler():
    if not SD.is_dir():
        print("data/raw/sd/ yok, SD listesi atlandı (SD kopyası Drive'dan elle konur)")
        return None
    satirlar, tanimsiz = [], []
    for d in sorted(SD.rglob("*")):
        if not d.is_file():
            continue
        m = SD_ADI.match(d.name)
        if not m:
            tanimsiz.append(d.relative_to(SD).as_posix())
            continue
        gun, sa, dk, gece = m.groups()
        satirlar.append({
            "dosya": d.relative_to(SD).as_posix(),
            "zaman": f"{gun}T{sa}:{dk}:00+03:00",
            "aydinlatma": "gece" if gece else "gunduz",
            "boyut_bayt": d.stat().st_size,
        })
    if tanimsiz:
        print(f"SD: adı tanınmayan {len(tanimsiz)} dosya atlandı, örnek: {tanimsiz[:3]}")
    df = pd.DataFrame(satirlar, columns=["dosya", "zaman", "aydinlatma", "boyut_bayt"])
    return df.sort_values(["zaman", "dosya"]).reset_index(drop=True)


def yaz(df, ad):
    df.to_csv(HAM / ad, index=False, encoding="utf-8")
    aralik = ""
    if "zaman" in df and df["zaman"].notna().any():
        z = df["zaman"].dropna()
        aralik = f", {z.min()} .. {z.max()}"
    print(f"{ad}: {len(df)} satır{aralik}")


def main():
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    ap = argparse.ArgumentParser(description="Supabase, ThingSpeak ve SD kopyasından data/raw/'a CSV")
    ap.add_argument("--sadece", nargs="+", choices=["supabase", "thingspeak", "sd"], help="sadece bu kaynaklar")
    kaynaklar = set(ap.parse_args().sadece or ["supabase", "thingspeak", "sd"])

    load_dotenv(KOK / ".env")
    HAM.mkdir(parents=True, exist_ok=True)

    if "supabase" in kaynaklar:
        url = os.getenv("SUPABASE_URL", "").rstrip("/")
        anahtar = os.getenv("SUPABASE_ANON_ANAHTAR", "")
        if not url or not anahtar:
            sys.exit(".env'de SUPABASE_URL ve SUPABASE_ANON_ANAHTAR olmalı (.env.example)")
        for tablo in SUPABASE_TABLOLARI:
            yaz(supabase_tablo(url, anahtar, tablo), f"{tablo}.csv")

    if "thingspeak" in kaynaklar:
        yaz(thingspeak(os.getenv("THINGSPEAK_KANAL", "3607099")), "thingspeak.csv")

    if "sd" in kaynaklar:
        df = sd_kareler()
        if df is not None:
            yaz(df, "sd_kareler.csv")


if __name__ == "__main__":
    main()
