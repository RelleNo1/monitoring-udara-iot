// Sistem Monitoring Lingkungan dan Kualitas Udara Ruangan berbasis IoT dan Edge Computing
// ESP32 DevKit V1, DHT11, MQ-135, modul LDR (DO), buzzer, relay, MQTT over TLS ke EMQX Cloud.
//
// Pembagian kerja dua inti:
//   Inti 1 (loop)         : baca sensor, ambil keputusan, nyalakan buzzer/relay.
//   Inti 0 (networkTask)  : WiFi, NTP, MQTT, kirim data, buffer saat offline.
// Karena jaringan berjalan di task terpisah, koneksi yang macet atau terputus
// tidak menghentikan pembacaan sensor maupun alarm lokal.
//
// Status: versi ini sudah diuji logikanya di komputer (test/test_edge_logic.cpp)
// tetapi BELUM diuji ulang pada perangkat keras. Lihat docs/lembar_pengujian.md.

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <PubSubClient.h>
#include <time.h>
#include "DHT.h"
#include "secrets.h"     // salin dari secrets.h.example
#include "edge_logic.h"

// ---------------- Pin ----------------
#define DHTPIN     4
#define DHTTYPE    DHT11
#define MQ135_PIN  34   // AO MQ-135 (sensor dipasok 5V, lihat catatan keterbatasan di README)
#define LDR_PIN    35   // DO modul LDR (digital saja, ambang diatur trimpot)
#define BUZZER_PIN 18
#define RELAY_PIN  19

// Level yang BELUM terverifikasi di perangkat keras. Jalankan
// firmware/uji_perangkat_keras terlebih dahulu, lalu sesuaikan dua baris ini.
const uint8_t RELAY_AKTIF = HIGH;  // HIGH bila relay active-HIGH, LOW bila active-LOW
const uint8_t LDR_GELAP   = HIGH;  // level DO saat gelap (umumnya HIGH pada modul LM393)

// ---------------- MQTT ----------------
static const char* TOPIC_DATA   = "proyek/ruangan/sensor";
static const char* TOPIC_STATUS = "proyek/ruangan/status";  // online/offline (retained + Last Will)
static const char* CLIENT_ID    = "esp32-udara-kelompok";    // tetap, agar sesi lama tergantikan

// ---------------- Objek ----------------
DHT dht(DHTPIN, DHTTYPE);
WiFiClientSecure espClient;
PubSubClient client(espClient);
edge::Decider decider;
edge::Window jendela;

struct Pesan { char json[320]; };
static const int UKURAN_ANTRIAN = 30;  // 30 paket x 10 detik = 5 menit buffer offline
QueueHandle_t antrian;
volatile bool mqttTerhubung = false;
volatile bool waktuSinkron = false;

// ---------------- Pembacaan sensor ----------------
int bacaGas() {
  // Median dari 5 pembacaan cepat untuk meredam derau ADC
  int a[5];
  for (int i = 0; i < 5; i++) { a[i] = analogRead(MQ135_PIN); delayMicroseconds(200); }
  for (int i = 1; i < 5; i++) {
    int v = a[i], j = i - 1;
    while (j >= 0 && a[j] > v) { a[j + 1] = a[j]; j--; }
    a[j + 1] = v;
  }
  return a[2];
}

uint32_t epochSekarang() {
  time_t t = time(nullptr);
  return t > 1700000000 ? (uint32_t)t : 0;  // 0 bila NTP belum sinkron
}

// ---------------- Task jaringan (inti 0) ----------------
void networkTask(void*) {
  Pesan tertunda;
  bool adaTertunda = false;
  uint32_t tWifi = 0, tMqtt = 0, tAlive = 0;
  uint32_t jeda = 5000;
  bool ntpMulai = false;
  bool pernahCobaWifi = false;

  for (;;) {
    uint32_t now = millis();

    if (WiFi.status() != WL_CONNECTED) {
      mqttTerhubung = false;
      if (!pernahCobaWifi || now - tWifi >= 10000) {
        pernahCobaWifi = true;
        tWifi = now;
        Serial.println("[NET] WiFi belum terhubung, mencoba lagi");
        WiFi.disconnect();
        WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
      }
    } else {
      if (!ntpMulai) {
        configTime(0, 0, "pool.ntp.org", "time.google.com");  // waktu UTC
        ntpMulai = true;
      }
      waktuSinkron = epochSekarang() != 0;

      if (!client.connected()) {
        mqttTerhubung = false;
        if (now - tMqtt >= jeda) {
          tMqtt = now;
          Serial.println("[NET] Menghubungkan ke broker MQTT");
          // Last Will: broker akan menerbitkan "offline" (retained) bila ESP32 putus mendadak
          bool ok = client.connect(CLIENT_ID, MQTT_USER, MQTT_PASS,
                                   TOPIC_STATUS, 1, true, "offline", true);
          if (ok) {
            client.publish(TOPIC_STATUS, "online", true);
            tAlive = now;
            jeda = 5000;
            Serial.println("[NET] MQTT terhubung");
          } else {
            Serial.printf("[NET] MQTT gagal, kode %d\n", client.state());
            jeda = jeda < 30000 ? jeda * 2 : 30000;  // backoff 5, 10, 20, 30 detik
          }
        }
      } else {
        mqttTerhubung = true;
        client.loop();

        // Ulangi "online" tiap 30 detik. Ini memperbaiki status retained bila Last Will
        // dari sesi lama sempat terbit setelah kita tersambung kembali.
        if (now - tAlive >= 30000) {
          tAlive = now;
          client.publish(TOPIC_STATUS, "online", true);
        }

        // Kirim paket yang tertunda lebih dulu, lalu isi antrian (maks 5 per putaran)
        for (int i = 0; i < 5; i++) {
          if (!adaTertunda) {
            if (xQueueReceive(antrian, &tertunda, 0) == pdTRUE) adaTertunda = true;
            else break;
          }
          if (client.publish(TOPIC_DATA, tertunda.json)) adaTertunda = false;
          else break;  // gagal kirim, simpan dan coba lagi nanti
        }
      }
    }
    vTaskDelay(pdMS_TO_TICKS(20));
  }
}

// ---------------- Setup ----------------
void setup() {
  Serial.begin(115200);
  dht.begin();

  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(RELAY_PIN, OUTPUT);
  pinMode(LDR_PIN, INPUT);
  digitalWrite(BUZZER_PIN, LOW);
  digitalWrite(RELAY_PIN, !RELAY_AKTIF);  // relay mati saat awal

  analogReadResolution(12);

  antrian = xQueueCreate(UKURAN_ANTRIAN, sizeof(Pesan));

  WiFi.mode(WIFI_STA);
  espClient.setCACert(CA_CERT);
  client.setServer(MQTT_HOST, MQTT_PORT);
  client.setBufferSize(512);      // bawaan 256 byte, terlalu kecil untuk JSON ini
  client.setKeepAlive(15);        // putusnya koneksi terdeteksi dalam sekitar 20 detik
  client.setSocketTimeout(5);

  xTaskCreatePinnedToCore(networkTask, "net", 12288, nullptr, 1, nullptr, 0);

  Serial.println("\n--- Monitoring udara aktif. Pemanasan MQ-135 3 menit, alarm gas ditahan ---");
}

// ---------------- Loop utama (inti 1) ----------------
void loop() {
  static uint32_t tSampel = 0, tDht = 0, tKirim = 0, tDhtOk = 0;
  static float suhu = NAN, hum = NAN;
  static bool pernahDht = false;
  static int gagalBerturut = 0;

  uint32_t now = millis();

  // Sampel 1 detik
  if (now - tSampel >= 1000) {
    tSampel = now;

    // DHT11 dibaca tiap 2 detik (batas aman, minimum sensor 1 detik)
    if (now - tDht >= 2000) {
      tDht = now;
      float t = dht.readTemperature();
      float h = dht.readHumidity();
      if (isnan(t) || isnan(h)) {
        gagalBerturut++;
      } else {
        suhu = t; hum = h; tDhtOk = now; pernahDht = true; gagalBerturut = 0;
        jendela.tambahDht(t, h);
      }
    }
    bool dhtSah = pernahDht && (now - tDhtOk) < 10000;

    int gas = bacaGas();
    bool gelap = digitalRead(LDR_PIN) == LDR_GELAP;

    decider.update(now, suhu, dhtSah, hum, dhtSah, gas);

    // Aktuator mengikuti keputusan yang SAMA dengan yang dikirim ke dashboard
    bool alarm = decider.alarm();
    digitalWrite(BUZZER_PIN, alarm ? HIGH : LOW);
    digitalWrite(RELAY_PIN, alarm ? RELAY_AKTIF : !RELAY_AKTIF);

    jendela.tambahSampel(decider.status(), gas, gelap);

    Serial.printf("[%lus] suhu=%.1f hum=%.1f gas=%d dasar=%d gelap=%d status=%s alarm=%d mqtt=%d\n",
                  (unsigned long)(now / 1000), suhu, hum, gas, decider.baseline(), gelap ? 1 : 0,
                  edge::teks(decider.status()), alarm ? 1 : 0, mqttTerhubung ? 1 : 0);
  }

  // Paket 10 detik
  if (now - tKirim >= 10000) {
    tKirim = now;
    bool dhtSah = pernahDht && (now - tDhtOk) < 10000;
    Pesan p;
    jendela.bangun(p.json, sizeof p.json, decider.alarm(), decider.pemanasan(now),
                   decider.baseline(), epochSekarang(), now / 1000, dhtSah);
    jendela.reset();

    // Antrian penuh: buang paket tertua, simpan yang terbaru
    if (xQueueSend(antrian, &p, 0) != pdTRUE) {
      Pesan buang;
      xQueueReceive(antrian, &buang, 0);
      xQueueSend(antrian, &p, 0);
    }
  }
}
