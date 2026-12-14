-- Barış Çiçeği IoT: Supabase şemasının kaydı.
-- Supabase'i Edanur kurdu. Bu dosya 14 Aralık 2026'da Supabase'in kataloğundan okunarak yazıldı
-- (tablolar, kısıtlar, indeksler, RLS, politikalar, yetkiler, Storage). Şemada değişiklik yapılmadı.
-- Panelde şema değişirse bu dosya aynı PR'da güncellenir.
-- Boş bir projede SQL Editor'de çalıştırılmak üzere sıralandı; bu haliyle çalıştırılıp denenmedi.

-- ============ Tablolar ============

-- Sensör kartı 5 dakikada bir ekler. zaman sunucunun ekleme anıdır (kart zaman göndermez).
-- yaprak_sicaklik ve delta_t boş kalır (MLX90614 arızalı, 1 Aralık).
create table public.olcumler (
  id bigint generated always as identity not null,
  zaman timestamp with time zone default now() not null,
  toprak_ham integer,
  toprak_yuzde real,
  hava_sicaklik real,
  hava_nem real,
  isik_ham integer,
  isik_yuzde real,
  yaprak_sicaklik real,
  delta_t real,
  vpd_kpa real,
  nem_egimi real,
  durum smallint,
  wifi_rssi integer,
  demo boolean default false not null,
  constraint olcumler_pkey PRIMARY KEY (id)
);

-- Kamera kartı her kareyi Storage'a yükledikten sonra ekler. zaman yükleme anıdır;
-- çekim anı dosya_yolu'ndaki addadır (YYYY-AA-GG/YYYY-AA-GG_SS-DD[_gece].jpg).
create table public.fotograflar (
  id bigint generated always as identity not null,
  zaman timestamp with time zone default now() not null,
  dosya_yolu text not null,
  boyut_bayt integer,
  aydinlatma text,
  demo boolean default false not null,
  etiket text,
  dongu smallint,
  constraint fotograflar_dosya_yolu_key UNIQUE (dosya_yolu),
  constraint fotograflar_pkey PRIMARY KEY (id),
  constraint fotograflar_aydinlatma_check CHECK ((aydinlatma = ANY (ARRAY['gunduz'::text, 'gece'::text]))),
  constraint fotograflar_etiket_check CHECK ((etiket = ANY (ARRAY['dik'::text, 'hafif_sarkmis'::text, 'solmus'::text])))
);

-- Boş. Gözlemler data/gozlem_gunlugu.csv'de tutulur.
create table public.gozlemler (
  id bigint generated always as identity not null,
  zaman timestamp with time zone not null,
  olay text not null,
  miktar_ml integer,
  aciklama text,
  yazan text,
  constraint gozlemler_pkey PRIMARY KEY (id),
  constraint gozlemler_olay_check CHECK ((olay = ANY (ARRAY['sulama'::text, 'ilk_sarkma'::text, 'tam_solma'::text, 'toparlandi'::text, 'yer_degisti'::text, 'firmware_guncellendi'::text, 'not'::text])))
);

CREATE INDEX olcumler_zaman ON public.olcumler USING btree (zaman);

CREATE INDEX fotograflar_zaman ON public.fotograflar USING btree (zaman);

-- ============ Erişim: anon sadece okur ve ekler ============

alter table public.olcumler enable row level security;

alter table public.fotograflar enable row level security;

alter table public.gozlemler enable row level security;

create policy "olcum ekle" on public.olcumler as permissive for insert to anon
  with check (true);

create policy "olcum oku" on public.olcumler as permissive for select to anon
  using (true);

create policy "foto ekle" on public.fotograflar as permissive for insert to anon
  with check (true);

create policy "foto oku" on public.fotograflar as permissive for select to anon
  using (true);

create policy "gozlem ekle" on public.gozlemler as permissive for insert to anon
  with check (true);

create policy "gozlem oku" on public.gozlemler as permissive for select to anon
  using (true);

-- Tablo yetkileri (14 Aralık'ta okunan hali):
--   anon:          INSERT, REFERENCES, SELECT, TRIGGER
--   authenticated: REFERENCES, TRIGGER, TRUNCATE
revoke all on public.olcumler, public.fotograflar, public.gozlemler from anon, authenticated;
grant select, insert, references, trigger on public.olcumler, public.fotograflar, public.gozlemler to anon;
grant references, trigger, truncate on public.olcumler, public.fotograflar, public.gozlemler to authenticated;

-- ============ Storage ============

-- Herkese açık depo, en çok 2 MB, sadece JPEG.
insert into storage.buckets (id, name, public, file_size_limit, allowed_mime_types)
values ('fotograflar', 'fotograflar', true, 2097152, '{image/jpeg}'::text[]);

-- anon okur ve yükler. Update ve delete politikası yok: üzerine yazma ve silme yapılamaz.
create policy "foto dosyasi okunur" on storage.objects as permissive for select to anon
  using ((bucket_id = 'fotograflar'::text));

create policy "kamera yukler" on storage.objects as permissive for insert to anon
  with check ((bucket_id = 'fotograflar'::text));
