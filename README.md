# Monitoring Lingkungan dan Kualitas Udara Ruangan Berbasis IoT dan Edge Computing

Proyek kelompok mata kuliah Internet of Things, Fakultas Ilmu Komputer, Universitas Brawijaya.
Dosen pengampu: Dr. Ir. Heru Nurwarsito, M.Kom.

Anggota dan pembagian tugas ada di makalah (bagian 1.6).

## Ringkasan

ESP32 membaca DHT11 (suhu, kelembapan), MQ-135 (gas) dan modul LDR (keluaran digital DO).
Keputusan AMAN / WASPADA / BAHAYA diambil di perangkat, buzzer dan relay mengikuti keputusan itu,
lalu rangkuman 10 detik dikirim ke EMQX Cloud lewat MQTT over TLS dan ditampilkan di Node-RED.

## Struktur

| Folder | Isi |
|---|---|
| `firmware/monitoring_udara` | Firmware utama (`.ino`), logika keputusan (`edge_logic.h`), contoh kredensial |
| `firmware/uji_perangkat_keras` | Sketsa uji relay, buzzer, DHT11, MQ-135 dan LDR |
| `test` | Uji unit logika keputusan (dijalankan di komputer, tanpa ESP32) |
| `docs` | Lembar pengujian perangkat keras |

## Cara memakai

1. Buka `firmware/monitoring_udara/`, salin `secrets.h.example` menjadi `secrets.h`, isi WiFi dan kredensial EMQX Cloud.
2. Pasang pustaka di Arduino IDE: PubSubClient (Nick O'Leary), DHT sensor library (Adafruit) beserta Adafruit Unified Sensor.
3. Pilih papan ESP32 Dev Module, unggah sketsa.
4. Jalankan dulu `firmware/uji_perangkat_keras` untuk memastikan jenis relay dan level LDR, lalu sesuaikan `RELAY_AKTIF` dan `LDR_GELAP`.

## Uji logika di komputer

```
g++ -std=c++17 -Wall -Wextra -o test_edge test/test_edge_logic.cpp
./test_edge
```

Hasil terakhir: 30 pemeriksaan lulus, 0 gagal.

## Status dan keterbatasan (jujur)

- Logika keputusan sudah diuji di komputer. Firmware lengkap BELUM dikompilasi dan diuji ulang di ESP32 karena perangkat keras dipinjam dari fakultas dan sudah dikembalikan.
- Hasil pada perangkat keras hanya berasal dari rekaman demo versi pertama (18 November 2026).
- DHT11 memiliki akurasi sekitar +-2 derajat C dan +-5 %RH, tidak dibandingkan dengan termometer acuan.
- MQ-135 dipasok 5 V dengan AO langsung ke GPIO34 tanpa pembagi tegangan. Pada udara bersih nilainya sekitar 335 (kurang lebih 0,27 V) sehingga aman, tetapi pada gas pekat keluaran dapat melebihi 3,3 V. Disarankan pembagi tegangan.
- Buzzer digerakkan langsung dari GPIO. Disarankan transistor.
- Jenis pemicu relay dan level gelap LDR belum terverifikasi.
- Ambang gas (1,25x dan 1,5x baseline udara bersih) adalah pilihan rancangan, bukan standar.
- Ambang suhu 30 C dan kelembapan 40 sampai 60 %RH mengacu pada Permenkes 1077/2011.
