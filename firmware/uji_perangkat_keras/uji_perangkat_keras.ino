// Sketsa uji perangkat keras. Jalankan SEBELUM firmware utama untuk memastikan:
//   1. Relay aktif pada level HIGH atau LOW (active-HIGH atau active-LOW)
//   2. Level DO modul LDR saat gelap (HIGH atau LOW)
//   3. Rentang nilai MQ-135 di udara bersih, dan apakah pernah mencapai 4095
//   4. DHT11 terbaca stabil tiap 2 detik
// Tidak memakai WiFi. Buka Serial Monitor pada 115200 baud dan catat hasilnya
// di docs/lembar_pengujian.md.

#include <Arduino.h>
#include "DHT.h"

#define DHTPIN     4
#define DHTTYPE    DHT11
#define MQ135_PIN  34
#define LDR_PIN    35
#define BUZZER_PIN 18
#define RELAY_PIN  19

DHT dht(DHTPIN, DHTTYPE);

void setup() {
  Serial.begin(115200);
  dht.begin();
  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(RELAY_PIN, OUTPUT);
  pinMode(LDR_PIN, INPUT);
  digitalWrite(BUZZER_PIN, LOW);
  analogReadResolution(12);
  Serial.println("=== UJI PERANGKAT KERAS ===");
  Serial.println("Relay akan berganti HIGH/LOW tiap 5 detik. Catat level mana yang membuat relay KLIK dan lampu/beban menyala.");
  Serial.println("Tutup dan buka modul LDR, catat level DO saat gelap. Dekatkan gas korek (tanpa api) untuk melihat nilai gas.");
}

void loop() {
  static uint32_t tRelay = 0, tBaca = 0, tDht = 0;
  static bool levelRelay = false;
  static int gasMin = 4095, gasMaks = 0;
  static float t = NAN, h = NAN;
  uint32_t now = millis();

  if (now - tRelay >= 5000) {
    tRelay = now;
    levelRelay = !levelRelay;
    digitalWrite(RELAY_PIN, levelRelay ? HIGH : LOW);
    Serial.printf("\n>>> RELAY_PIN = %s (dengarkan klik relay dan lihat beban)\n", levelRelay ? "HIGH" : "LOW");
    // bunyi pendek buzzer sebagai penanda pergantian
    digitalWrite(BUZZER_PIN, HIGH); delay(150); digitalWrite(BUZZER_PIN, LOW);
  }

  if (now - tDht >= 2000) {
    tDht = now;
    t = dht.readTemperature();
    h = dht.readHumidity();
  }

  if (now - tBaca >= 1000) {
    tBaca = now;
    int gas = analogRead(MQ135_PIN);
    if (gas < gasMin) gasMin = gas;
    if (gas > gasMaks) gasMaks = gas;
    int ldr = digitalRead(LDR_PIN);
    Serial.printf("suhu=%.1f hum=%.1f | gas=%d (min %d, maks %d%s) | LDR DO=%s\n",
                  t, h, gas, gasMin, gasMaks, gasMaks >= 4095 ? ", PENUH 4095" : "",
                  ldr ? "HIGH" : "LOW");
  }
}
