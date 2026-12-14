#!/usr/bin/env python3
"""Sensör kartı kalibrasyon ölçümü (toprak nemi ve LDR).

Kart TEST_MODU 1 ile çalışırken seri ekrandaki "toprak ham=" ve "isik ham="
değerlerini okur, her adımda 20 geçerli okuma toplar, ham okumaları
data/kalibrasyon/<sensör>_ham.csv'nin sonuna ekler ve her adımın özetini yazar.

- config.h'yi değiştirmez; önerilen değerleri (TOPRAK_HAM_KURU / TOPRAK_HAM_ISLAK,
  LDR_TERS) sadece ekrana yazar.
- data/kalibrasyon.md'deki ilgili tabloyu sadece onay verilirse (ya da --md-yaz ile) günceller.

Kullanım:
    python firmware/sensor_kart/kalibrasyon_olc.py              # toprak, etkileşimli, portu kendisi bulur
    python firmware/sensor_kart/kalibrasyon_olc.py --port COM5
    python firmware/sensor_kart/kalibrasyon_olc.py --adim 2     # sadece 2. adım, Enter beklemez
    python firmware/sensor_kart/kalibrasyon_olc.py --adim 4 --md-yaz
    python firmware/sensor_kart/kalibrasyon_olc.py --sensor ldr
    python firmware/sensor_kart/kalibrasyon_olc.py --sensor ldr --adim 1

PlatformIO seri ekranı açıkken çalışmaz (port meşgul olur).
"""
import argparse
import csv
import datetime as dt
import difflib
import math
import re
import statistics
import sys
import time
from pathlib import Path

try:
    import serial
    from serial.tools import list_ports
except ImportError:
    sys.exit("pyserial kurulu değil. Kur: pip install pyserial")

KOK = Path(__file__).resolve().parents[2]
KALIBRASYON_KLASORU = KOK / "data" / "kalibrasyon"
MD_YOLU = KOK / "data" / "kalibrasyon.md"

BAUD = 115200
OKUMA_SAYISI = 20
ADC_UST = 4095          # ESP32 ADC 12 bit
SESSIZ_UYARI_SN = 15    # bu kadar süre geçerli okuma gelmezse uyar
AZAMI_SESSIZLIK_SN = 120  # --adim modunda bu kadar süre geçerli okuma gelmezse dur

# (CSV'deki adım kodu, ekranda sorulan metin, kalibrasyon.md tablosundaki Durum hücresi)
TOPRAK_ADIMLARI = [
    ("kuru_hava", "Çatal havada (kuru)",
     "Çatal havada (kuru)"),
    ("islak_su", "Çatal bardak suda (sadece metal kısım)",
     "Çatal bardak suda (sadece metal kısım)"),
    ("saksi_sulama_oncesi", "Çatal saksıda, sulamadan önce",
     "Saksıda, sulamadan önce"),
    ("saksi_sulama_sonrasi", "Çatal saksıda, bol sulamadan 1 saat sonra",
     "Saksıda, bol sulamadan 1 saat sonra"),
]
LDR_ADIMLARI = [
    ("elle_kapali", "LDR elle kapalı", "Elle kapalı"),
    ("oda_isigi", "Oda ışığı", "Oda ışığı"),
    ("lamba_pencere", "Masa lambası / pencere", "Masa lambası / pencere"),
]

SENSORLER = {
    "toprak": {
        "adimlar": TOPRAK_ADIMLARI,
        "csv": KALIBRASYON_KLASORU / "toprak_ham.csv",
        "degerler": ["toprak_ham", "isik_ham"],  # CSV'ye yazılan ham değer sütunları
        "ana": "toprak_ham",                     # geçerli okuma için şart, özeti çıkarılan değer
        "md_bolum": "## Toprak nemi",
    },
    "ldr": {
        "adimlar": LDR_ADIMLARI,
        "csv": KALIBRASYON_KLASORU / "ldr_ham.csv",
        "degerler": ["isik_ham"],
        "ana": "isik_ham",
        "md_bolum": "## LDR",
    },
}

DESENLER = {
    "toprak_ham": re.compile(r"toprak ham=(-?\d+)"),
    "isik_ham": re.compile(r"isik ham=(-?\d+)"),
}

# ESP32 kartlarındaki yaygın USB-seri çipleri
BILINEN_USB_VID = {0x10C4: "CP210x", 0x1A86: "CH340", 0x0403: "FTDI"}


def simdi():
    return dt.datetime.now().astimezone()


def csv_basligi(sensor):
    return ["zaman", "oturum", "adim", "okuma_no"] + sensor["degerler"]


# ---------------- Seri port ----------------
def port_bul():
    portlar = list(list_ports.comports())
    adaylar = [p for p in portlar if p.vid in BILINEN_USB_VID]
    if len(adaylar) == 1:
        p = adaylar[0]
        print(f"Port bulundu: {p.device} ({p.description})")
        return p.device
    if not portlar:
        sys.exit("Hiç seri port bulunamadı. Kart USB'ye takılı mı, kablo veri kablosu mu?")
    print("Port kendiliğinden seçilemedi. Bulunan portlar:")
    for p in portlar:
        print(f"  {p.device}  {p.description}")
    sys.exit("Doğru portu --port ile ver, örneğin: --port COM5")


def port_ac(port):
    s = serial.Serial()
    s.port = port
    s.baudrate = BAUD
    s.timeout = 1
    s.dtr = False  # açarken kartı resetlememeye çalış
    s.rts = False
    try:
        s.open()
    except serial.SerialException as e:
        sys.exit(f"{port} açılamadı: {e}\n"
                 "PlatformIO seri ekranı ya da başka bir seri program açıksa kapat.")
    return s


def satir_ayristir(satir, ana):
    """TEST_MODU satırındaki ham değerleri {sütun: değer} olarak döndürür.

    `ana` değer yoksa ya da ADC aralığı dışındaysa None döner.
    """
    sonuc = {}
    for ad, desen in DESENLER.items():
        m = desen.search(satir)
        sonuc[ad] = int(m.group(1)) if m else None
    if sonuc[ana] is None or not 0 <= sonuc[ana] <= ADC_UST:
        return None
    return sonuc


def okuma_topla(s, adet, ana, azami_sessizlik=None):
    """Tampondaki eski satırları atıp `adet` geçerli okuma toplar.

    azami_sessizlik verilirse o kadar saniye geçerli okuma gelmediğinde TimeoutError atar.
    """
    s.reset_input_buffer()
    okumalar = []
    baslangic = son_gecerli = time.monotonic()
    uyarildi = False
    while len(okumalar) < adet:
        if azami_sessizlik and time.monotonic() - son_gecerli > azami_sessizlik:
            raise TimeoutError(f"{azami_sessizlik} sn geçerli okuma gelmedi, adım yarıda kaldı "
                               f"({len(okumalar)}/{adet}). CSV'ye yazılmadı.")
        # Adımda hiç okuma gelmediyse bir kez uyar (TEST_MODU 0'da satırlar dakikada bir gelir)
        if not okumalar and not uyarildi and time.monotonic() - baslangic > SESSIZ_UYARI_SN:
            print(f"  {SESSIZ_UYARI_SN} sn'dir okuma yok. TEST_MODU 1'de ~2 sn'de, TEST_MODU 0'da "
                  "dakikada bir satır gelir. Hiç gelmiyorsa port ve seri ekranı kontrol et (Ctrl+C ile çık).")
            uyarildi = True
        ham = s.readline()
        if not ham.endswith(b"\n"):
            continue  # boş ya da yarım satır (tampon temizlendikten sonraki ilk satır gibi)
        degerler = satir_ayristir(ham.decode("utf-8", errors="replace"), ana)
        if degerler is None:
            continue
        son_gecerli = time.monotonic()
        okumalar.append((simdi(), degerler))
        metin = "  ".join(f"{ad.replace('_', ' ')}={v}" for ad, v in degerler.items())
        print(f"  {len(okumalar):2d}/{adet}  {metin}")
    return okumalar


# ---------------- CSV ----------------
def csv_kontrol(yol, baslik):
    """Var olan CSV'nin başlığı farklıysa ölçüme başlamadan dur."""
    if yol.exists() and yol.stat().st_size > 0:
        with yol.open(newline="", encoding="utf-8") as f:
            mevcut = next(csv.reader(f), [])
        if mevcut != baslik:
            sys.exit(f"{yol} başlığı beklenenden farklı: {mevcut}\n"
                     f"Beklenen: {baslik}. Dosyaya dokunmadım.")


def csv_ekle(yol, baslik, satirlar):
    yol.parent.mkdir(parents=True, exist_ok=True)
    yeni = not yol.exists() or yol.stat().st_size == 0
    with yol.open("a", newline="", encoding="utf-8") as f:
        w = csv.writer(f)
        if yeni:
            w.writerow(baslik)
        w.writerows(satirlar)


# ---------------- Özet ve öneriler ----------------
def ozet(degerler):
    return {
        "ortalama": statistics.fmean(degerler),
        "en_kucuk": min(degerler),
        "en_buyuk": max(degerler),
        "std": statistics.stdev(degerler) if len(degerler) > 1 else 0.0,
    }


def ozet_yaz(etiket, o, n):
    print(f"  {etiket}: n={n}  ortalama={o['ortalama']:.1f}  en küçük={o['en_kucuk']}  "
          f"en büyük={o['en_buyuk']}  std={o['std']:.1f}")


def toprak_onerisi(sonuclar, adimlar):
    print("\nconfig.h için öneri (config.h DEĞİŞTİRİLMEDİ):")
    kuru = sonuclar.get("kuru_hava")
    islak = sonuclar.get("islak_su")
    print(f"  #define TOPRAK_HAM_KURU   {round(kuru['ozet']['ortalama'])}" if kuru
          else "  TOPRAK_HAM_KURU: 'Çatal havada' adımı ölçülmedi")
    print(f"  #define TOPRAK_HAM_ISLAK  {round(islak['ozet']['ortalama'])}" if islak
          else "  TOPRAK_HAM_ISLAK: 'bardak suda' adımı ölçülmedi")
    if not (kuru and islak):
        return
    k, i = kuru["ozet"]["ortalama"], islak["ozet"]["ortalama"]
    if k <= i:
        print("  UYARI: kuru değer ıslaktan büyük olmalı (main.cpp bu yönü varsayıyor). "
              "Bağlantıyı ya da ölçümü kontrol et.")
        return
    # main.cpp > hamdanYuzde ile aynı formül; önerilen değerlerle saksı ölçümleri kaç % çıkıyor
    for kod, _, etiket in adimlar[2:]:
        if kod in sonuclar:
            ham = sonuclar[kod]["ozet"]["ortalama"]
            yuzde = min(max(100.0 * (k - ham) / (k - i), 0.0), 100.0)
            print(f"  Bu değerlerle '{etiket}': ~%{yuzde:.0f}")


def ldr_onerisi(sonuclar, adimlar):
    print("\nconfig.h için öneri (config.h DEĞİŞTİRİLMEDİ):")
    karanlik = sonuclar.get("elle_kapali")
    aydinlik = next((sonuclar[k] for k in ("lamba_pencere", "oda_isigi") if k in sonuclar), None)
    if not (karanlik and aydinlik):
        print("  LDR_TERS: 'Elle kapalı' ve en az bir aydınlık adım (oda ışığı ya da lamba) gerekli.")
        return
    k, a = karanlik["ozet"], aydinlik["ozet"]
    fark = a["ortalama"] - k["ortalama"]
    if abs(fark) <= 3 * math.hypot(k["std"], a["std"]):
        print(f"  UYARI: karanlık ile aydınlık arasındaki fark ({fark:+.0f}) gürültüden ayırt "
              "edilemiyor. LDR bağlantısını kontrol et; LDR_TERS önerilmedi.")
        return
    ters = 1 if fark < 0 else 0
    print(f"  Işık arttıkça ham değer {'düşüyor' if ters else 'artıyor'} "
          f"(karanlık {k['ortalama']:.0f} -> aydınlık {a['ortalama']:.0f}).")
    print(f"  #define LDR_TERS {ters}")
    if all(c in sonuclar for c in ("elle_kapali", "oda_isigi", "lamba_pencere")):
        o = sonuclar["oda_isigi"]["ozet"]["ortalama"]
        l = sonuclar["lamba_pencere"]["ozet"]["ortalama"]
        if not min(k["ortalama"], l) <= o <= max(k["ortalama"], l):
            print("  UYARI: oda ışığı değeri karanlık ile lamba arasında değil; ölçüm koşullarını kontrol et.")
    # main.cpp > olc() ile aynı formül; önerilen LDR_TERS ile her adımın isik_yuzde değeri
    for kod, _, etiket in adimlar:
        if kod in sonuclar:
            y = 100.0 * sonuclar[kod]["ozet"]["ortalama"] / ADC_UST
            print(f"  Bu değerle '{etiket}': isik_yuzde ~%{100.0 - y if ters else y:.0f}")


ONERILER = {"toprak": toprak_onerisi, "ldr": ldr_onerisi}


def hucreler(satir):
    s = satir.strip()
    if not s.startswith("|"):
        return None
    return [c.strip() for c in s.strip("|").split("|")]


def md_bolumu(satirlar, baslik):
    bas = next((n for n, s in enumerate(satirlar) if s.startswith(baslik)), None)
    if bas is None:
        return None
    son = next((n for n in range(bas + 1, len(satirlar)) if satirlar[n].startswith("## ")),
               len(satirlar))
    return bas, son


def md_onerisi(sonuclar, adimlar, bolum_basligi, mod="sor"):
    """mod: "sor" (onay ister), "goster" (sadece diff), "yaz" (sormadan yazar)."""
    if not MD_YOLU.exists():
        print(f"\n{MD_YOLU} yok, tablo önerisi atlandı.")
        return
    metin = MD_YOLU.read_bytes().decode("utf-8")
    nl = "\r\n" if "\r\n" in metin else "\n"
    eski = metin.split(nl)
    yeni = list(eski)

    for kod, _, etiket in adimlar:
        if kod not in sonuclar:
            continue
        bolum = md_bolumu(yeni, bolum_basligi)
        if bolum is None:
            print(f"\nkalibrasyon.md'de '{bolum_basligi}' bölümü bulunamadı, tablo önerisi atlandı.")
            return
        eslesen = [n for n in range(*bolum)
                   if (h := hucreler(yeni[n])) and len(h) >= 4 and h[1] == etiket]
        if not eslesen:
            print(f"\nUYARI: tabloda '{etiket}' satırı yok, bu adımı elle ekle.")
            continue
        n = eslesen[-1]
        h = hucreler(yeni[n])
        r = sonuclar[kod]
        satir = f"| {r['tarih']} | {etiket} | {round(r['ozet']['ortalama'])} | {h[3]} |".replace("|  |", "| |")
        if h[0] == "" and h[2] == "":
            yeni[n] = satir           # boş satırı doldur
        else:
            yeni.insert(n + 1, satir)  # dolu satıra dokunma, altına yeni ölçüm ekle

    if yeni == eski:
        return
    print("\ndata/kalibrasyon.md için önerilen değişiklik:")
    for d in difflib.unified_diff(eski, yeni, "kalibrasyon.md (şimdiki)", "kalibrasyon.md (önerilen)",
                                  lineterm="", n=1):
        print("  " + d)
    if mod == "goster":
        print("kalibrasyon.md'ye yazılmadı (yazmak için --md-yaz).")
        return
    if mod == "sor":
        cevap = input("Bu değişikliği data/kalibrasyon.md'ye yazayım mı? [e/H]: ").strip().lower()
        if cevap != "e":
            print("kalibrasyon.md değiştirilmedi.")
            return
    MD_YOLU.write_bytes(nl.join(yeni).encode("utf-8"))
    print("kalibrasyon.md güncellendi.")


# ---------------- Ana akış ----------------
def main():
    for akis in (sys.stdout, sys.stderr):
        if hasattr(akis, "reconfigure"):
            akis.reconfigure(encoding="utf-8", errors="replace")
    ap = argparse.ArgumentParser(description="Sensör kartı kalibrasyon ölçümü (TEST_MODU 1).")
    ap.add_argument("--port", help="Seri port, örn. COM5. Verilmezse otomatik bulunur.")
    ap.add_argument("--sensor", choices=SENSORLER, default="toprak",
                    help="Kalibre edilecek sensör (varsayılan: toprak).")
    ap.add_argument("--adim", type=int, metavar="N",
                    help="Sadece bu adımı Enter beklemeden ölç (etkileşimsiz mod). Toprak 1-4, LDR 1-3.")
    ap.add_argument("--md-yaz", action="store_true",
                    help="--adim ile: kalibrasyon.md önerisini sormadan yaz. Verilmezse sadece gösterir.")
    args = ap.parse_args()
    sensor = SENSORLER[args.sensor]
    adimlar = sensor["adimlar"]
    if args.adim is not None and not 1 <= args.adim <= len(adimlar):
        ap.error(f"--adim {args.sensor} için 1-{len(adimlar)} arası olmalı.")
    if args.md_yaz and args.adim is None:
        ap.error("--md-yaz sadece --adim ile kullanılır; etkileşimli modda betik zaten sorar.")

    baslik = csv_basligi(sensor)
    csv_kontrol(sensor["csv"], baslik)
    s = port_ac(args.port or port_bul())
    oturum = simdi().isoformat(timespec="seconds")
    print(f"Sensör: {args.sensor}. Ham okumalar şuraya eklenecek: {sensor['csv']}")
    print(f"Her adımda {OKUMA_SAYISI} geçerli okuma toplanır "
          f"(TEST_MODU 1'de adım başına ~1 dk, TEST_MODU 0'da ~{OKUMA_SAYISI} dk).")

    secili = [adimlar[args.adim - 1]] if args.adim else adimlar
    sonuclar = {}
    try:
        for kod, soru, etiket in secili:
            print(f"\n=== {soru} ===")
            if not args.adim and \
                    input("Hazır olunca Enter'a bas, atlamak için s yazıp Enter: ").strip().lower() == "s":
                print("  atlandı.")
                continue
            okumalar = okuma_topla(s, OKUMA_SAYISI, sensor["ana"],
                                   AZAMI_SESSIZLIK_SN if args.adim else None)
            csv_ekle(sensor["csv"], baslik,
                     [[z.isoformat(timespec="seconds"), oturum, kod, n]
                      + ["" if d[c] is None else d[c] for c in sensor["degerler"]]
                      for n, (z, d) in enumerate(okumalar, 1)])
            o = ozet([d[sensor["ana"]] for _, d in okumalar])
            sonuclar[kod] = {"tarih": okumalar[0][0].date().isoformat(), "ozet": o}
            ozet_yaz(etiket, o, len(okumalar))
    except KeyboardInterrupt:
        print("\nYarıda kesildi. Tamamlanan adımlar CSV'ye yazıldı, yarım kalan adım yazılmadı.")
    except TimeoutError as e:
        sys.exit(f"\nHATA: {e}")
    finally:
        s.close()

    if not sonuclar:
        print("\nHiç adım ölçülmedi.")
        return
    print("\n===== Özet =====")
    for kod, _, etiket in adimlar:
        if kod in sonuclar:
            ozet_yaz(etiket, sonuclar[kod]["ozet"], OKUMA_SAYISI)
    ONERILER[args.sensor](sonuclar, adimlar)
    md_onerisi(sonuclar, adimlar, sensor["md_bolum"],
               "yaz" if args.md_yaz else ("goster" if args.adim else "sor"))


if __name__ == "__main__":
    main()
