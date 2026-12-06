// edge_logic.h
// Logika keputusan di sisi edge (ESP32). Sengaja tidak memakai fungsi Arduino
// sama sekali, sehingga bisa diuji di komputer biasa (lihat test/test_edge_logic.cpp).
//
// Isi:
//   - Decider : menentukan status AMAN / WASPADA / BAHAYA dengan histeresis,
//               masa pemanasan MQ-135 dan baseline udara bersih.
//   - Window  : merangkum sampel 1 detik menjadi satu paket JSON per 10 detik.
//
// Catatan sumber ambang batas:
//   - Suhu 18 sampai 30 C dan kelembapan 40 sampai 60 %RH mengacu pada persyaratan
//     kualitas udara dalam ruang di Permenkes No. 1077/MENKES/PER/V/2011.
//   - Ambang gas BUKAN dari standar. MQ-135 memberi nilai ADC mentah tanpa kalibrasi
//     ke ppm, jadi ambangnya dibuat relatif terhadap baseline udara bersih yang
//     diukur sendiri saat menyala (rasio 1,25x dan 1,5x). Rasio ini pilihan
//     rancangan yang perlu divalidasi lewat pengujian, bukan nilai baku.
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <math.h>

namespace edge {

enum Status : uint8_t { AMAN = 0, WASPADA = 1, BAHAYA = 2 };

inline const char* teks(Status s) {
  return s == BAHAYA ? "BAHAYA" : (s == WASPADA ? "WASPADA" : "AMAN");
}

struct Config {
  // Suhu: BAHAYA saat > 30 C, kembali normal saat < 29 C (histeresis 1 C)
  float suhuBahayaOn = 30.0f;
  float suhuBahayaOff = 29.0f;

  // Kelembapan: WASPADA di luar 40 sampai 60 %RH, lepas setelah masuk 42 sampai 58
  float humMin = 40.0f;
  float humMax = 60.0f;
  float humHisteresis = 2.0f;

  // Gas: ambang relatif terhadap baseline udara bersih
  float gasWaspadaRasio = 1.25f;
  float gasBahayaRasio = 1.50f;
  float gasFaktorLepas = 0.92f;   // histeresis: lepas saat turun ke 92% ambang
  int gasBahayaMaks = 3500;       // batas atas ambang bahaya (ADC 12 bit, maks 4095)
  int gasBaselineMaks = 2800;     // baseline di atas ini dianggap tidak layak dipakai

  uint32_t tahanBahayaMs = 5000;      // BAHAYA bertahan minimal 5 detik
  uint32_t pemanasanMs = 180000;      // masa pemanasan MQ-135, 3 menit
  uint32_t jendelaBaselineMs = 30000; // 30 detik terakhir pemanasan dipakai sebagai baseline
};

class Decider {
 public:
  explicit Decider(const Config& c = Config()) : cfg(c) {}

  bool pemanasan(uint32_t now) const { return now < cfg.pemanasanMs; }
  bool gasSiap() const { return gasReady; }
  int baseline() const { return baselineGas; }
  Status status() const { return cur; }
  bool alarm() const { return cur == BAHAYA; }

  // now          : waktu sejak menyala (ms)
  // suhu/hum     : pembacaan DHT11 terakhir yang sah (abaikan bila *Valid == false)
  // gas          : pembacaan ADC MQ-135 (0 sampai 4095)
  void update(uint32_t now, float suhu, bool suhuValid, float hum, bool humValid, int gas) {
    // --- baseline udara bersih dari 30 detik terakhir masa pemanasan ---
    if (now + cfg.jendelaBaselineMs >= cfg.pemanasanMs && now < cfg.pemanasanMs) {
      baseSum += gas;
      baseN++;
    }
    if (!baselineSelesai && now >= cfg.pemanasanMs) {
      baselineSelesai = true;
      if (baseN >= 10) {
        baselineGas = (int)(baseSum / baseN);
        gasReady = baselineGas <= cfg.gasBaselineMaks;
      }
    }

    // --- suhu ---
    if (suhuValid) {
      if (!tBahaya && suhu > cfg.suhuBahayaOn) tBahaya = true;
      else if (tBahaya && suhu < cfg.suhuBahayaOff) tBahaya = false;
    }

    // --- kelembapan ---
    if (humValid) {
      bool luar = hum < cfg.humMin || hum > cfg.humMax;
      bool dalam = hum >= cfg.humMin + cfg.humHisteresis && hum <= cfg.humMax - cfg.humHisteresis;
      if (!hWaspada && luar) hWaspada = true;
      else if (hWaspada && dalam) hWaspada = false;
    }

    // --- gas (hanya setelah pemanasan selesai dan baseline layak) ---
    if (gasReady) {
      float bahayaOn = fminf(baselineGas * cfg.gasBahayaRasio, (float)cfg.gasBahayaMaks);
      float waspadaOn = fminf(baselineGas * cfg.gasWaspadaRasio, bahayaOn * 0.9f);
      if (!gBahaya && gas >= bahayaOn) gBahaya = true;
      else if (gBahaya && gas < bahayaOn * cfg.gasFaktorLepas) gBahaya = false;
      if (!gWaspada && gas >= waspadaOn) gWaspada = true;
      else if (gWaspada && gas < waspadaOn * cfg.gasFaktorLepas) gWaspada = false;
    }

    // --- gabungan ---
    Status mentah = (tBahaya || gBahaya) ? BAHAYA : ((hWaspada || gWaspada) ? WASPADA : AMAN);
    if (mentah == BAHAYA) {
      lastBahayaMs = now;
      cur = BAHAYA;
    } else if (cur == BAHAYA && (now - lastBahayaMs) < cfg.tahanBahayaMs) {
      cur = BAHAYA;  // masih dalam masa tahan
    } else {
      cur = mentah;
    }
  }

 private:
  Config cfg;
  bool tBahaya = false, hWaspada = false, gBahaya = false, gWaspada = false;
  bool baselineSelesai = false, gasReady = false;
  long long baseSum = 0;
  int baseN = 0;
  int baselineGas = 0;
  uint32_t lastBahayaMs = 0;
  Status cur = AMAN;
};

// Perangkum 10 detik. Status paket = status TERBURUK selama jendela, bukan rata-rata,
// sehingga lonjakan singkat tidak hilang dan dashboard selalu sejalan dengan buzzer.
class Window {
 public:
  Window() { reset(); }

  void reset() {
    sumT = sumH = 0;
    maxT = -1000.0f;
    nDht = 0;
    sumGas = 0;
    maxGas = 0;
    nGas = 0;
    nGelap = 0;
    terburuk = AMAN;
  }

  void tambahDht(float t, float h) {
    sumT += t;
    sumH += h;
    if (t > maxT) maxT = t;
    nDht++;
  }

  void tambahSampel(Status s, int gas, bool gelap) {
    if (s > terburuk) terburuk = s;
    sumGas += gas;
    if (gas > maxGas) maxGas = gas;
    nGas++;
    if (gelap) nGelap++;
  }

  Status statusTerburuk() const { return terburuk; }
  int jumlahSampelGas() const { return nGas; }

  // Menulis JSON ke out. Mengembalikan panjang string (seperti snprintf).
  int bangun(char* out, size_t n, bool alarm, bool pemanasan, int baseline,
             uint32_t epoch, uint32_t upDetik, bool dhtOk) const {
    char sT[16], sTm[16], sH[16];
    if (nDht > 0) {
      snprintf(sT, sizeof sT, "%.1f", sumT / nDht);
      snprintf(sTm, sizeof sTm, "%.1f", maxT);
      snprintf(sH, sizeof sH, "%.1f", sumH / nDht);
    } else {
      strcpy(sT, "null");
      strcpy(sTm, "null");
      strcpy(sH, "null");
    }
    int gasRata = nGas > 0 ? (int)(sumGas / nGas) : 0;
    int gelapPersen = nGas > 0 ? (int)((nGelap * 100L) / nGas) : 0;
    return snprintf(out, n,
                    "{\"suhu\":%s,\"suhu_maks\":%s,\"kelembaban\":%s,"
                    "\"gas\":%d,\"gas_maks\":%d,\"gas_baseline\":%d,"
                    "\"gelap_persen\":%d,\"cahaya\":\"%s\","
                    "\"status\":\"%s\",\"alarm\":%s,\"pemanasan\":%s,\"dht_ok\":%s,"
                    "\"ts\":%lu,\"up\":%lu}",
                    sT, sTm, sH, gasRata, maxGas, baseline, gelapPersen,
                    gelapPersen >= 50 ? "GELAP" : "TERANG", teks(terburuk),
                    alarm ? "true" : "false", pemanasan ? "true" : "false",
                    dhtOk ? "true" : "false", (unsigned long)epoch, (unsigned long)upDetik);
  }

 private:
  float sumT, sumH, maxT;
  int nDht;
  long long sumGas;
  int maxGas, nGas, nGelap;
  Status terburuk;
};

}  // namespace edge
