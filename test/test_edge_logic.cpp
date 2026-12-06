// Uji logika keputusan edge di komputer biasa (bukan di ESP32).
// Build : g++ -std=c++17 -Wall -o test_edge_logic test/test_edge_logic.cpp
// Jalan : ./test_edge_logic
// Ini menguji logika (histeresis, pemanasan, baseline, lonjakan, JSON), bukan
// sensor, WiFi, atau waktu nyata pada perangkat keras.
#include <cstdio>
#include <cstdlib>
#include <string>
#include "../firmware/monitoring_udara/edge_logic.h"

using namespace edge;

static int gagal = 0, lulus = 0;
#define CEK(kond, pesan) do { if (kond) { lulus++; printf("  [LULUS] %s\n", pesan); } \
  else { gagal++; printf("  [GAGAL] %s  (baris %d)\n", pesan, __LINE__); } } while (0)

static const uint32_t SETELAH_PEMANASAN = 200000;  // ms, lewat masa pemanasan

// Menyiapkan Decider yang sudah melewati pemanasan dengan baseline gas tertentu
static Decider siap(int baselineGas) {
  Decider d;
  for (uint32_t t = 0; t < 180000; t += 1000) {
    // 0 sampai 150 detik: nilai tinggi (sensor masih panas), tidak boleh memicu alarm
    int g = (t < 150000) ? 3000 : baselineGas;
    d.update(t, 25.0f, true, 50.0f, true, g);
    if (d.status() != AMAN) { printf("  pemanasan memicu status %s pada t=%u\n", teks(d.status()), t); }
  }
  d.update(180000, 25.0f, true, 50.0f, true, baselineGas);
  return d;
}

static void uji_pemanasan_dan_baseline() {
  printf("\n[1] Pemanasan dan baseline\n");
  Decider d;
  bool pernahAlarm = false;
  for (uint32_t t = 0; t < 180000; t += 1000) {
    int g = (t < 150000) ? 3800 : 1200;  // sangat tinggi saat panas awal
    d.update(t, 25.0f, true, 50.0f, true, g);
    if (d.status() != AMAN) pernahAlarm = true;
  }
  CEK(!pernahAlarm, "gas tinggi selama pemanasan tidak memicu alarm");
  d.update(180000, 25.0f, true, 50.0f, true, 1200);
  CEK(d.gasSiap(), "baseline siap setelah pemanasan");
  CEK(d.baseline() >= 1195 && d.baseline() <= 1205, "baseline hanya dari 30 detik terakhir (sekitar 1200, bukan 3800)");
}

static void uji_suhu_histeresis() {
  printf("\n[2] Suhu dan histeresis\n");
  Decider d = siap(1200);
  uint32_t t = SETELAH_PEMANASAN;
  d.update(t, 29.5f, true, 50.0f, true, 1200);
  CEK(d.status() == AMAN, "29,5 C aman");
  t += 1000; d.update(t, 30.2f, true, 50.0f, true, 1200);
  CEK(d.status() == BAHAYA, "30,2 C bahaya");
  t += 1000; d.update(t, 29.6f, true, 50.0f, true, 1200);
  CEK(d.status() == BAHAYA, "turun ke 29,6 C masih bahaya (histeresis, belum di bawah 29,0)");
  t += 1000; d.update(t, 28.9f, true, 50.0f, true, 1200);
  CEK(d.status() == BAHAYA, "28,9 C masih bahaya karena masa tahan 5 detik belum lewat");
  t += 6000; d.update(t, 28.9f, true, 50.0f, true, 1200);
  CEK(d.status() == AMAN, "28,9 C setelah 6 detik kembali aman");

  // Suhu berayun di sekitar ambang: alarm tidak boleh berkedip
  Decider e = siap(1200);
  int perubahan = 0;
  bool sebelum = false;
  t = SETELAH_PEMANASAN;
  for (int i = 0; i < 120; i++) {
    float s = (i % 2 == 0) ? 30.1f : 29.9f;
    e.update(t, s, true, 50.0f, true, 1200);
    if (e.alarm() != sebelum) { perubahan++; sebelum = e.alarm(); }
    t += 1000;
  }
  CEK(perubahan == 1, "suhu berayun 29,9 / 30,1 selama 2 menit hanya menyalakan alarm satu kali");
}

static void uji_kelembapan() {
  printf("\n[3] Kelembapan\n");
  Decider d = siap(1200);
  uint32_t t = SETELAH_PEMANASAN;
  d.update(t, 25.0f, true, 39.0f, true, 1200);
  CEK(d.status() == WASPADA, "39 %RH waspada");
  t += 1000; d.update(t, 25.0f, true, 41.0f, true, 1200);
  CEK(d.status() == WASPADA, "41 %RH masih waspada (histeresis, perlu 42)");
  t += 1000; d.update(t, 25.0f, true, 43.0f, true, 1200);
  CEK(d.status() == AMAN, "43 %RH aman");
  t += 1000; d.update(t, 25.0f, true, 61.0f, true, 1200);
  CEK(d.status() == WASPADA, "61 %RH waspada");
  CEK(!d.alarm(), "waspada tidak menyalakan buzzer");
}

static void uji_gas() {
  printf("\n[4] Gas relatif terhadap baseline 1200 (waspada >= 1500, bahaya >= 1800)\n");
  Decider d = siap(1200);
  uint32_t t = SETELAH_PEMANASAN;
  d.update(t, 25.0f, true, 50.0f, true, 1400);
  CEK(d.status() == AMAN, "1400 aman");
  t += 1000; d.update(t, 25.0f, true, 50.0f, true, 1600);
  CEK(d.status() == WASPADA, "1600 waspada");
  t += 1000; d.update(t, 25.0f, true, 50.0f, true, 1900);
  CEK(d.status() == BAHAYA && d.alarm(), "1900 bahaya dan alarm menyala");
  t += 1000; d.update(t, 25.0f, true, 50.0f, true, 1700);
  CEK(d.status() == BAHAYA, "1700 masih bahaya (di atas titik lepas 1656)");
  t += 7000; d.update(t, 25.0f, true, 50.0f, true, 1300);
  CEK(d.status() == AMAN, "1300 setelah masa tahan kembali aman");

  Decider tinggi = siap(3000);  // baseline terlalu tinggi
  CEK(!tinggi.gasSiap(), "baseline 3000 (di atas 2800) ditolak, alarm gas dinonaktifkan");
  tinggi.update(SETELAH_PEMANASAN, 25.0f, true, 50.0f, true, 4000);
  CEK(tinggi.status() == AMAN, "tanpa baseline layak, gas tidak memicu alarm");
}

static void uji_lonjakan_dan_json() {
  printf("\n[5] Lonjakan singkat tidak hilang dari paket 10 detik, dan JSON valid\n");
  Decider d = siap(1200);
  Window w;
  uint32_t t = SETELAH_PEMANASAN;
  for (int i = 0; i < 10; i++) {
    int g = (i == 4) ? 2000 : 1200;  // satu detik lonjakan
    if (i % 2 == 0) { d.update(t, 25.0f, true, 50.0f, true, g); w.tambahDht(25.0f, 50.0f); }
    else d.update(t, 25.0f, true, 50.0f, true, g);
    w.tambahSampel(d.status(), g, i < 3);
    t += 1000;
  }
  char buf[400];
  w.bangun(buf, sizeof buf, d.alarm(), d.pemanasan(t), d.baseline(), 1796518800u, t / 1000, true);
  printf("  JSON: %s\n", buf);
  FILE* f = fopen("/tmp/contoh_json.txt", "a"); if (f) { fprintf(f, "%s\n", buf); fclose(f); }
  std::string s(buf);
  CEK(s.find("\"status\":\"BAHAYA\"") != std::string::npos, "status paket BAHAYA walau rata-rata gas rendah (lonjakan 1 detik)");
  CEK(s.find("\"gas_maks\":2000") != std::string::npos, "gas_maks mencatat puncak 2000");
  CEK(s.find("\"gelap_persen\":30") != std::string::npos, "3 dari 10 sampel gelap menjadi 30 persen");
  CEK(s.find("\"cahaya\":\"TERANG\"") != std::string::npos, "30 persen gelap berarti TERANG");
  CEK(s.find("\"ts\":1796518800") != std::string::npos, "timestamp ikut terkirim");

  // DHT gagal sepanjang jendela: suhu null, JSON tetap valid
  Window k;
  k.tambahSampel(AMAN, 1200, false);
  k.bangun(buf, sizeof buf, false, false, 1200, 0, 5, false);
  printf("  JSON tanpa DHT: %s\n", buf);
  f = fopen("/tmp/contoh_json.txt", "a"); if (f) { fprintf(f, "%s\n", buf); fclose(f); }
  s = buf;
  CEK(s.find("\"suhu\":null") != std::string::npos && s.find("\"dht_ok\":false") != std::string::npos,
      "DHT gagal menghasilkan suhu null dan dht_ok false");
  CEK(strlen(buf) < 320, "panjang JSON masih di bawah ukuran buffer 320 byte");
}

static void uji_tahan_bahaya() {
  printf("\n[6] Masa tahan alarm\n");
  Decider d = siap(1200);
  uint32_t t = SETELAH_PEMANASAN;
  d.update(t, 31.0f, true, 50.0f, true, 1200);
  t += 1000; d.update(t, 25.0f, true, 50.0f, true, 1200);  // penyebab hilang, suhu di bawah 29
  CEK(d.alarm(), "1 detik setelah penyebab hilang alarm masih menyala");
  t += 5000; d.update(t, 25.0f, true, 50.0f, true, 1200);
  CEK(!d.alarm(), "6 detik setelah penyebab hilang alarm mati");
}

int main() {
  remove("/tmp/contoh_json.txt");
  uji_pemanasan_dan_baseline();
  uji_suhu_histeresis();
  uji_kelembapan();
  uji_gas();
  uji_lonjakan_dan_json();
  uji_tahan_bahaya();
  printf("\nHasil: %d lulus, %d gagal\n", lulus, gagal);
  return gagal == 0 ? 0 : 1;
}
