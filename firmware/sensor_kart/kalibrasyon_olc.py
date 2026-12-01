#!/usr/bin/env python3
"""Toprak nemi sensörü kalibrasyon ölçümü.

Kart TEST_MODU 1 ile çalışırken seri ekrandaki "toprak ham=" ve "isik ham="
değerlerini okur, dört adımda 20'şer geçerli okuma toplar, ham okumaları
data/kalibrasyon/toprak_ham.csv'nin sonuna ekler ve her adımın özetini yazar.

- config.h'yi değiştirmez; TOPRAK_HAM_KURU / TOPRAK_HAM_ISLAK önerisini sadece ekrana yazar.
- data/kalibrasyon.md'deki toprak tablosunu sadece onay verilirse günceller.

Kullanım:
    python firmware/sensor_kart/kalibrasyon_olc.py              # etkileşimli, portu kendisi bulur
    python firmware/sensor_kart/kalibrasyon_olc.py --port COM5
    python firmware/sensor_kart/kalibrasyon_olc.py --adim 2     # sadece 2. adım, Enter beklemez
    python firmware/sensor_kart/kalibrasyon_olc.py --adim 4 --md-yaz

PlatformIO seri ekranı açıkken çalışmaz (port meşgul olur).
"""
import argparse
import csv
import datetime as dt
import difflib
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
CSV_YOLU = KOK / "data" / "kalibrasyon" / "toprak_ham.csv"
MD_YOLU = KOK / "data" / "kalibrasyon.md"

BAUD = 115200
OKUMA_SAYISI = 20
ADC_UST = 4095          # ESP32 ADC 12 bit
SESSIZ_UYARI_SN = 15    # bu kadar süre geçerli okuma gelmezse uyar
AZAMI_SESSIZLIK_SN = 120  # --adim modunda bu kadar süre geçerli okuma gelmezse dur

# (CSV'deki adım kodu, ekranda sorulan metin, kalibrasyon.md tablosundaki Durum hücresi)
ADIMLAR = [
    ("kuru_hava", "Çatal havada (kuru)",
     "Çatal havada (kuru)"),
    ("islak_su", "Çatal bardak suda (sadece metal kısım)",
     "Çatal bardak suda (sadece metal kısım)"),
    ("saksi_sulama_oncesi", "Çatal saksıda, sulamadan önce",
     "Saksıda, sulamadan önce"),
    ("saksi_sulama_sonrasi", "Çatal saksıda, bol sulamadan 1 saat sonra",
     "Saksıda, bol sulamadan 1 saat sonra"),
]

CSV_BASLIK = ["zaman", "oturum", "adim", "okuma_no", "toprak_ham", "isik_ham"]
TOPRAK_RE = re.compile(r"toprak ham=(-?\d+)")
ISIK_RE = re.compile(r"isik ham=(-?\d+)")

# ESP32 kartlarındaki yaygın USB-seri çipleri
BILINEN_USB_VID = {0x10C4: "CP210x", 0x1A86: "CH340", 0x0403: "FTDI"}


def simdi():
    return dt.datetime.now().astimezone()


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


def satir_ayristir(satir):
    """TEST_MODU satırından (toprak_ham, isik_ham) döndürür; geçersizse None."""
    t = TOPRAK_RE.search(satir)
    if not t:
        return None
    toprak = int(t.group(1))
    if not 0 <= toprak <= ADC_UST:
        return None
    i = ISIK_RE.search(satir)
    isik = int(i.group(1)) if i else None
    return toprak, isik


def okuma_topla(s, adet, azami_sessizlik=None):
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
        sonuc = satir_ayristir(ham.decode("utf-8", errors="replace"))
        if sonuc is None:
            continue
        son_gecerli = time.monotonic()
        toprak, isik = sonuc
        okumalar.append((simdi(), toprak, isik))
        print(f"  {len(okumalar):2d}/{adet}  toprak ham={toprak}  isik ham={isik}")
    return okumalar


# ---------------- CSV ----------------
def csv_kontrol():
    """Var olan CSV'nin başlığı farklıysa ölçüme başlamadan dur."""
    if CSV_YOLU.exists() and CSV_YOLU.stat().st_size > 0:
        with CSV_YOLU.open(newline="", encoding="utf-8") as f:
            baslik = next(csv.reader(f), [])
        if baslik != CSV_BASLIK:
            sys.exit(f"{CSV_YOLU} başlığı beklenenden farklı: {baslik}\n"
                     f"Beklenen: {CSV_BASLIK}. Dosyaya dokunmadım.")


def csv_ekle(satirlar):
    CSV_YOLU.parent.mkdir(parents=True, exist_ok=True)
    yeni = not CSV_YOLU.exists() or CSV_YOLU.stat().st_size == 0
    with CSV_YOLU.open("a", newline="", encoding="utf-8") as f:
        w = csv.writer(f)
        if yeni:
            w.writerow(CSV_BASLIK)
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


def config_onerisi(sonuclar):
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
    for kod, _, etiket in ADIMLAR[2:]:
        if kod in sonuclar:
            ham = sonuclar[kod]["ozet"]["ortalama"]
            yuzde = min(max(100.0 * (k - ham) / (k - i), 0.0), 100.0)
            print(f"  Bu değerlerle '{etiket}': ~%{yuzde:.0f}")


def hucreler(satir):
    s = satir.strip()
    if not s.startswith("|"):
        return None
    return [c.strip() for c in s.strip("|").split("|")]


def toprak_bolumu(satirlar):
    bas = next((n for n, s in enumerate(satirlar) if s.startswith("## Toprak nemi")), None)
    if bas is None:
        return None
    son = next((n for n in range(bas + 1, len(satirlar)) if satirlar[n].startswith("## ")),
               len(satirlar))
    return bas, son


def md_onerisi(sonuclar, mod="sor"):
    """mod: "sor" (onay ister), "goster" (sadece diff), "yaz" (sormadan yazar)."""
    if not MD_YOLU.exists():
        print(f"\n{MD_YOLU} yok, tablo önerisi atlandı.")
        return
    metin = MD_YOLU.read_bytes().decode("utf-8")
    nl = "\r\n" if "\r\n" in metin else "\n"
    eski = metin.split(nl)
    yeni = list(eski)

    for kod, _, etiket in ADIMLAR:
        if kod not in sonuclar:
            continue
        bolum = toprak_bolumu(yeni)
        if bolum is None:
            print("\nkalibrasyon.md'de '## Toprak nemi' bölümü bulunamadı, tablo önerisi atlandı.")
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
    ap = argparse.ArgumentParser(description="Toprak nemi sensörü kalibrasyon ölçümü (TEST_MODU 1).")
    ap.add_argument("--port", help="Seri port, örn. COM5. Verilmezse otomatik bulunur.")
    ap.add_argument("--adim", type=int, choices=range(1, len(ADIMLAR) + 1), metavar="1-4",
                    help="Sadece bu adımı Enter beklemeden ölç (etkileşimsiz mod).")
    ap.add_argument("--md-yaz", action="store_true",
                    help="--adim ile: kalibrasyon.md önerisini sormadan yaz. Verilmezse sadece gösterir.")
    args = ap.parse_args()
    if args.md_yaz and not args.adim:
        ap.error("--md-yaz sadece --adim ile kullanılır; etkileşimli modda betik zaten sorar.")

    csv_kontrol()
    s = port_ac(args.port or port_bul())
    oturum = simdi().isoformat(timespec="seconds")
    print(f"Ham okumalar şuraya eklenecek: {CSV_YOLU}")
    print(f"Her adımda {OKUMA_SAYISI} geçerli okuma toplanır "
          f"(TEST_MODU 1'de adım başına ~1 dk, TEST_MODU 0'da ~{OKUMA_SAYISI} dk).")

    secili = [ADIMLAR[args.adim - 1]] if args.adim else ADIMLAR
    sonuclar = {}
    try:
        for kod, soru, etiket in secili:
            print(f"\n=== {soru} ===")
            if not args.adim and \
                    input("Hazır olunca Enter'a bas, atlamak için s yazıp Enter: ").strip().lower() == "s":
                print("  atlandı.")
                continue
            okumalar = okuma_topla(s, OKUMA_SAYISI, AZAMI_SESSIZLIK_SN if args.adim else None)
            csv_ekle([[z.isoformat(timespec="seconds"), oturum, kod, n, t, "" if i is None else i]
                      for n, (z, t, i) in enumerate(okumalar, 1)])
            o = ozet([t for _, t, _ in okumalar])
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
    for kod, _, etiket in ADIMLAR:
        if kod in sonuclar:
            ozet_yaz(etiket, sonuclar[kod]["ozet"], OKUMA_SAYISI)
    config_onerisi(sonuclar)
    md_onerisi(sonuclar, "yaz" if args.md_yaz else ("goster" if args.adim else "sor"))


if __name__ == "__main__":
    main()
