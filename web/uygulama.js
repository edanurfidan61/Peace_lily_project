// Barış Çiçeği web sayfası (T2): son durum, son değerler ve grafikler.
// Veri Supabase olcumler tablosundan, publishable (anon) anahtarla; ayar.js'te (ayar.example.js).
// Normalde demo=false satırlar; sayfa ?demo=1 ile açılınca sadece demo=true satırlar (sunum).
(function () {
  "use strict";

  const VERI_GELMIYOR_DK = 15; // son ölçüm bundan eskiyse uyarı (IMPLEMENTATION_PLAN.md T2)
  const DONGU_BASLANGIC = "2026-12-05T14:51:00+03:00"; // Döngü 2: günlükteki sulama
  const BOSLUK_DK = 15; // iki ölçüm arası bundan uzunsa çizgi kesilir (o arada veri yok)
  const YENILEME_SN = 60;
  const SAYFA = 1000; // Supabase bir istekte en çok 1000 satır döndürür
  const DURUM = { 0: "NORMAL", 1: "YAKINDA SULA", 2: "SULA" };
  const SERILER = [
    { alan: "toprak_yuzde", ad: "Toprak nemi", birim: "%", ondalik: 1, kutu: "d-toprak" },
    { alan: "hava_sicaklik", ad: "Hava sıcaklığı", birim: "°C", ondalik: 1, kutu: "d-sicaklik" },
    { alan: "hava_nem", ad: "Hava nemi", birim: "%", ondalik: 1, kutu: "d-nem" },
    { alan: "vpd_kpa", ad: "VPD", birim: "kPa", ondalik: 2, kutu: "d-vpd" },
    { alan: "isik_yuzde", ad: "Işık", birim: "%", ondalik: 0, kutu: "d-isik" },
  ];
  const ALANLAR = ["zaman", ...SERILER.map((s) => s.alan), "durum"].join(",");
  // Geçersiz ölçümler gösterilmez. ml/ayar.json > gecersiz_araliklar ile aynı tutulacak.
  // Anlamı da aynı: bas dakikası dahil; bitDahil ise bit dakikası da dahil, değilse hariç.
  const GECERSIZ_ARALIKLAR = [
    { bas: "2026-12-11T19:56:00+03:00", bit: "2026-12-11T21:54:00+03:00", bitDahil: false }, // kurulum
    { bas: "2026-12-11T23:45:00+03:00", bit: "2026-12-11T23:46:00+03:00", bitDahil: true }, // toprak sıçraması
    { bas: "2026-12-12T00:06:00+03:00", bit: "2026-12-12T00:31:00+03:00", bitDahil: true }, // 00:30 kadraj ayarı sırasında
    { bas: "2026-12-17T21:55:00+03:00", bit: "2026-12-18T15:00:00+03:00", bitDahil: false }, // taşınma, sensör kablosu ayrık
  ].map((a) => ({ bas: Date.parse(a.bas), bit: Date.parse(a.bit) + (a.bitDahil ? 60000 : 0) }));
  // DHT22'nin tam 0 °C ve %0 okuması ölçülemedi sayılır: hava ve VPD boş (ml/ayar.json > dht_sifir)
  const HAVA = ["hava_sicaklik", "hava_nem", "vpd_kpa"];
  // Durum simgeleri (sabit SVG; veri değil): onay, ünlem, damla
  const SIMGE = {
    0: '<svg viewBox="0 0 24 24" fill="none" stroke="var(--normal)" stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round"><circle cx="12" cy="12" r="9.5"/><path d="M7.5 12.5l3 3 6-6.5"/></svg>',
    1: '<svg viewBox="0 0 24 24" fill="none" stroke="var(--yakinda)" stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round"><path d="M12 3.5l9.5 16.5h-19z"/><path d="M12 10v4.5"/><path d="M12 17.5v.01"/></svg>',
    2: '<svg viewBox="0 0 24 24" fill="none" stroke="var(--sula)" stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round"><path d="M12 3s6.5 7.2 6.5 11.5a6.5 6.5 0 0 1-13 0C5.5 10.2 12 3 12 3z"/></svg>',
  };

  const DEMO = new URLSearchParams(location.search).get("demo") === "1";
  const AYAR = window.AYAR || {};
  const $ = (id) => document.getElementById(id);

  const zamanBicim = new Intl.DateTimeFormat("tr-TR", {
    timeZone: "Europe/Istanbul", day: "numeric", month: "short", hour: "2-digit", minute: "2-digit",
  });
  const sayiBicim = {};
  function sayi(deger, ondalik) {
    if (deger === null || deger === undefined || Number.isNaN(deger)) return "-";
    sayiBicim[ondalik] ||= new Intl.NumberFormat("tr-TR", { minimumFractionDigits: ondalik, maximumFractionDigits: ondalik });
    return sayiBicim[ondalik].format(deger);
  }
  function once(ms) {
    const dk = Math.round(ms / 60000);
    if (dk < 1) return "az önce";
    if (dk < 60) return `${dk} dk önce`;
    const sa = Math.floor(dk / 60);
    if (sa < 24) return `${sa} sa ${dk % 60} dk önce`;
    return `${Math.floor(sa / 24)} gün ${sa % 24} sa önce`;
  }
  function renk(ad) {
    return getComputedStyle(document.documentElement).getPropertyValue(`--${ad}`).trim();
  }
  function uyar(metin) {
    const b = $("uyari");
    b.textContent = metin || "";
    b.hidden = !metin;
  }

  // ---------- Veri ----------
  if (!AYAR.SUPABASE_URL || !AYAR.SUPABASE_ANON_ANAHTAR) {
    uyar("web/ayar.js yok ya da eksik: ayar.example.js'i ayar.js adıyla kopyalayıp doldur.");
    return;
  }
  const db = window.supabase.createClient(AYAR.SUPABASE_URL, AYAR.SUPABASE_ANON_ANAHTAR, {
    auth: { persistSession: false },
  });

  async function sonOlcum() {
    const { data, error } = await db.from("olcumler").select(ALANLAR).eq("demo", DEMO)
      .order("zaman", { ascending: false }).limit(1);
    if (error) throw error;
    return data[0] || null;
  }

  async function olcumler(baslangic) {
    const sonuc = [];
    for (let i = 0; ; i += SAYFA) {
      let q = db.from("olcumler").select(ALANLAR).eq("demo", DEMO)
        .order("zaman", { ascending: true }).range(i, i + SAYFA - 1);
      if (baslangic) q = q.gte("zaman", baslangic.toISOString());
      const { data, error } = await q;
      if (error) throw error;
      sonuc.push(...data);
      if (data.length < SAYFA) return sonuc;
    }
  }

  function dhtSifir(r) {
    if (!r || r.hava_sicaklik !== 0 || r.hava_nem !== 0) return r;
    const k = { ...r };
    HAVA.forEach((a) => (k[a] = null));
    return k;
  }
  function temizle(satirlar) {
    const sonuc = satirlar.filter((r) => {
      const t = Date.parse(r.zaman);
      return !GECERSIZ_ARALIKLAR.some((a) => t >= a.bas && t < a.bit);
    }).map(dhtSifir);
    return { satirlar: sonuc, gecersiz: satirlar.length - sonuc.length };
  }

  // ---------- Son durum ----------
  function durumuGoster(son) {
    const kart = $("durum-karti");
    if (!son) {
      kart.dataset.durum = "";
      $("durum-adi").textContent = "-";
      $("son-zaman").textContent = "Son ölçüm yok";
      SERILER.forEach((s) => ($(s.kutu).textContent = "-"));
      uyar(DEMO ? "Henüz demo ölçümü yok." : "Henüz ölçüm yok.");
      return;
    }
    const d = son.durum;
    kart.dataset.durum = d in DURUM ? String(d) : "";
    kart.querySelector(".durum-simge").innerHTML = SIMGE[d] || "";
    $("durum-adi").textContent = DURUM[d] || "-";
    const t = new Date(son.zaman);
    const yas = Date.now() - t.getTime();
    $("son-zaman").textContent = `Son ölçüm: ${zamanBicim.format(t)} (${once(yas)})`;
    SERILER.forEach((s) => ($(s.kutu).textContent = `${sayi(son[s.alan], s.ondalik)} ${s.birim}`));
    uyar(yas > VERI_GELMIYOR_DK * 60000
      ? `Veri gelmiyor: son ölçüm ${once(yas)} geldi. Kart ya da internet bağlantısı kontrol edilmeli.`
      : "");
  }

  // ---------- Grafikler ----------
  // Dikey çizgi: işaretçinin altındaki zamanı gösterir
  const dikeyCizgi = {
    id: "dikeyCizgi",
    afterDatasetsDraw(chart) {
      const aktif = chart.tooltip && chart.tooltip.getActiveElements();
      if (!aktif || !aktif.length) return;
      const x = aktif[0].element.x;
      const { top, bottom } = chart.chartArea;
      const ctx = chart.ctx;
      ctx.save();
      ctx.strokeStyle = renk("eksen");
      ctx.lineWidth = 1;
      ctx.beginPath();
      ctx.moveTo(x, top);
      ctx.lineTo(x, bottom);
      ctx.stroke();
      ctx.restore();
    },
  };
  // Son değer: çizginin sonunda nokta (yüzey renginde halkalı) ve değeri
  const sonDeger = {
    id: "sonDeger",
    afterDatasetsDraw(chart, _args, opts) {
      const veri = chart.data.datasets[0].data;
      const meta = chart.getDatasetMeta(0);
      for (let i = veri.length - 1; i >= 0; i--) {
        if (veri[i].y === null) continue;
        const el = meta.data[i];
        if (!el) return;
        const ctx = chart.ctx;
        ctx.save();
        ctx.beginPath();
        ctx.arc(el.x, el.y, 4, 0, 2 * Math.PI);
        ctx.fillStyle = renk("seri");
        ctx.strokeStyle = renk("yuzey");
        ctx.lineWidth = 2;
        ctx.fill();
        ctx.stroke();
        // Değer, çizginin üstünde okunsun diye yüzey renginde küçük bir zeminle
        const metin = `${sayi(veri[i].y, opts.ondalik)} ${opts.birim}`;
        ctx.font = "600 12px system-ui, -apple-system, 'Segoe UI', sans-serif";
        const gen = ctx.measureText(metin).width;
        const ust = el.y - 26 > chart.chartArea.top;
        const y = ust ? el.y - 22 : el.y + 8; // etiket kutusunun üst kenarı
        ctx.fillStyle = renk("yuzey");
        ctx.fillRect(el.x - 8 - gen - 3, y, gen + 6, 16);
        ctx.fillStyle = renk("yazi");
        ctx.textAlign = "right";
        ctx.textBaseline = "middle";
        ctx.fillText(metin, el.x - 8, y + 8);
        ctx.restore();
        return;
      }
    },
  };

  function noktalar(satirlar, alan) {
    const p = [];
    let onceki = null;
    for (const r of satirlar) {
      const t = Date.parse(r.zaman);
      if (onceki !== null && t - onceki > BOSLUK_DK * 60000) p.push({ x: onceki + 1, y: null });
      p.push({ x: t, y: r[alan] === undefined ? null : r[alan] });
      onceki = t;
    }
    return p;
  }

  const grafikler = {};
  function grafikKur(s) {
    const kart = document.createElement("article");
    kart.className = "grafik";
    const h = document.createElement("h2");
    h.textContent = `${s.ad} `;
    const b = document.createElement("span");
    b.className = "birim";
    b.textContent = `(${s.birim})`;
    h.appendChild(b);
    const alan = document.createElement("div");
    alan.className = "grafik-alan";
    const tuval = document.createElement("canvas");
    tuval.setAttribute("role", "img");
    tuval.setAttribute("aria-label", `${s.ad} grafiği; değerler aşağıdaki tabloda`);
    alan.appendChild(tuval);
    const bos = document.createElement("p");
    bos.className = "grafik-bos";
    bos.hidden = true;
    bos.textContent = "Bu aralıkta ölçüm yok.";
    kart.append(h, alan, bos);
    $("grafikler").appendChild(kart);

    const grafik = new Chart(tuval, {
      type: "line",
      data: { datasets: [{ data: [], borderWidth: 2, pointRadius: 0, pointHoverRadius: 4, pointHoverBorderWidth: 2,
        tension: 0, spanGaps: false, borderJoinStyle: "round", borderCapStyle: "round" }] },
      options: {
        responsive: true, maintainAspectRatio: false, animation: false, normalized: true,
        layout: { padding: { top: 4, right: 4 } },
        interaction: { mode: "index", intersect: false, axis: "x" },
        plugins: {
          legend: { display: false },
          sonDeger: { birim: s.birim, ondalik: s.ondalik },
          tooltip: {
            displayColors: false,
            callbacks: {
              title: (ogeler) => zamanBicim.format(new Date(ogeler[0].parsed.x)),
              label: (oge) => `${sayi(oge.parsed.y, s.ondalik)} ${s.birim}  ${s.ad}`,
            },
          },
        },
        scales: {
          // Gece yarısı çentikleri (major) tarihle yazılır: 48 saatte saatin hangi güne ait olduğu belli olsun
          x: { type: "time", time: { displayFormats: { minute: "HH:mm", hour: "HH:mm", day: "dd.MM" } },
            ticks: { maxRotation: 0, autoSkip: true, maxTicksLimit: 6, major: { enabled: true },
              font: (c) => (c.tick && c.tick.major ? { weight: "600" } : undefined) } },
          y: { ticks: { maxTicksLimit: 5 }, border: { display: false } },
        },
      },
      plugins: [dikeyCizgi, sonDeger],
    });
    grafikler[s.alan] = { grafik, bos };
  }

  function renkleriUygula() {
    const r = { seri: renk("seri"), yuzey: renk("yuzey"), yazi2: renk("yazi-ikincil"), cizgi: renk("cizgi"), eksen: renk("eksen"),
      yazi: renk("yazi") };
    Object.values(grafikler).forEach(({ grafik }) => {
      const ds = grafik.data.datasets[0];
      ds.borderColor = r.seri;
      ds.pointHoverBackgroundColor = r.seri;
      ds.pointHoverBorderColor = r.yuzey;
      const { x, y } = grafik.options.scales;
      for (const eksen of [x, y]) {
        eksen.grid = { color: r.cizgi, lineWidth: 1 };
        eksen.ticks.color = r.yazi2;
      }
      x.border = { color: r.eksen };
      const ip = grafik.options.plugins.tooltip;
      ip.backgroundColor = r.yuzey;
      ip.titleColor = r.yazi2;
      ip.bodyColor = r.yazi;
      ip.borderColor = r.eksen;
      ip.borderWidth = 1;
      grafik.update("none");
    });
  }

  function grafikleriGuncelle(satirlar) {
    SERILER.forEach((s) => {
      const { grafik, bos } = grafikler[s.alan];
      grafik.data.datasets[0].data = noktalar(satirlar, s.alan);
      bos.hidden = satirlar.length > 0;
      grafik.update("none");
    });
  }

  function tabloyuGuncelle(satirlar) {
    const govde = $("tablo-govde");
    const parca = document.createDocumentFragment();
    for (let i = satirlar.length - 1; i >= 0; i--) {
      const r = satirlar[i];
      const tr = document.createElement("tr");
      const hucreler = [zamanBicim.format(new Date(r.zaman)), ...SERILER.map((s) => sayi(r[s.alan], s.ondalik)),
        DURUM[r.durum] || "-"];
      for (const h of hucreler) {
        const td = document.createElement("td");
        td.textContent = h;
        tr.appendChild(td);
      }
      parca.appendChild(tr);
    }
    govde.replaceChildren(parca);
  }

  // ---------- Akış ----------
  let aralik = "48";
  let calisiyor = false;
  async function yenile() {
    if (calisiyor) return;
    calisiyor = true;
    $("grafikler").classList.add("yukleniyor");
    try {
      const baslangic = aralik === "48" ? new Date(Date.now() - 48 * 3600000) : (DEMO ? null : new Date(DONGU_BASLANGIC));
      const [son, ham] = await Promise.all([sonOlcum(), olcumler(baslangic)]);
      const { satirlar, gecersiz } = temizle(ham);
      durumuGoster(dhtSifir(son));
      grafikleriGuncelle(satirlar);
      tabloyuGuncelle(satirlar);
      const kapsam = satirlar.length
        ? `${zamanBicim.format(new Date(satirlar[0].zaman))} – ${zamanBicim.format(new Date(satirlar[satirlar.length - 1].zaman))}`
        : "ölçüm yok";
      $("dip-not").textContent = `Veri: Supabase olcumler${DEMO ? " (demo)" : ""}, ${satirlar.length} ölçüm (${kapsam})` +
        `${gecersiz ? `; geçersiz ${gecersiz} ölçüm gösterilmiyor` : ""}. Saatler +03. Son yenileme ${zamanBicim.format(new Date())}.`;
    } catch (hata) {
      uyar(`Veri alınamadı: ${hata.message || hata}`);
    } finally {
      $("grafikler").classList.remove("yukleniyor");
      calisiyor = false;
    }
  }

  if (DEMO) $("demo-bandi").hidden = false;
  SERILER.forEach(grafikKur);
  renkleriUygula();
  matchMedia("(prefers-color-scheme: dark)").addEventListener("change", renkleriUygula);
  document.querySelectorAll(".suzgec button").forEach((dugme) => {
    dugme.addEventListener("click", () => {
      aralik = dugme.dataset.aralik;
      document.querySelectorAll(".suzgec button").forEach((b) => b.setAttribute("aria-pressed", String(b === dugme)));
      yenile();
    });
  });
  yenile();
  setInterval(yenile, YENILEME_SN * 1000);
})();
