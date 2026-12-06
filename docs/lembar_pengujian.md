# Lembar Pengujian Perangkat Keras (belum terisi)

Lembar ini disiapkan untuk diisi saat perangkat keras tersedia. Kolom hasil sengaja kosong.
Setiap skenario diulang minimal 5 kali. Catat nilai nyata, bukan sekadar "sesuai".

| No | Skenario | Cara uji | Ulangan 1 sampai 5 | Rata-rata | Catatan |
|---|---|---|---|---|---|
| 1 | Udara bersih setelah pemanasan 3 menit | Diamkan 10 menit, catat gas dan baseline | | | |
| 2 | Suhu naik melewati 30 C | Hangatkan DHT11, bandingkan dengan termometer acuan | | | |
| 3 | Suhu turun di bawah 29 C | Dinginkan, amati alarm padam | | | |
| 4 | Gas naik | Dekatkan sumber uap alkohol, catat gas dan waktu alarm | | | |
| 5 | LDR gelap dan terang | Tutup modul, catat level DO dan persen gelap | | | |
| 6 | WiFi diputus 60 detik | Matikan hotspot saat BAHAYA, catat apakah buzzer tetap bunyi | | | |
| 7 | Paket tertunda terkirim ulang | Nyalakan hotspot, hitung paket yang masuk | | | |
| 8 | Last Will | Cabut daya ESP32, catat waktu "offline" muncul | | | |
| 9 | Latensi | Selisih `ts` pada JSON dengan waktu terima di Node-RED | | | |
| 10 | Jenis relay | Jalankan `uji_perangkat_keras`, catat level yang menyalakan relay | | | |
