#pragma once
// Bu dosyayı aynı klasöre "secrets.h" adıyla kopyala ve doldur.
// secrets.h git'e gönderilmez (.gitignore).

// Ev WiFi'si
#define WIFI1_AD    "ev_wifi_adi"
#define WIFI1_SIFRE "ev_wifi_sifresi"
// Bitkinin yanındaki etkin nokta (T420) / telefon hotspot'u
#define WIFI2_AD    "etkin_nokta_adi"
#define WIFI2_SIFRE "etkin_nokta_sifresi"

// Supabase (Project Settings -> API). Publishable anahtar; sadece apikey başlığıyla gönderilir.
#define SUPABASE_URL          "https://xxxxxxxx.supabase.co"
#define SUPABASE_ANON_ANAHTAR "sb_publishable_..."
