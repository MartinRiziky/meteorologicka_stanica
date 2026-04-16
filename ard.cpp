#include <DHT.h>
#include <WiFiNINA.h>
#include <ArduinoHttpClient.h>

// ========== NASTAVENIA ==========
const char* WIFI_SSID = "Obyvacka2";
const char* WIFI_PASS = "cintorinska258";
const char* FIREBASE_HOST = "pocasie-6c962-default-rtdb.firebaseio.com";

// ========== PINY ==========
#define DHT_PIN 4
#define DHT_TYPE DHT11
#define RAIN_PIN 2
#define WIND_SPEED_PIN 3
#define WIND_DIR_PIN A0

// ========== CASOVE INTERVALY ==========
const unsigned long MEASURE_INTERVAL = 30000;
const unsigned long RAIN_DEBOUNCE = 1000;
const unsigned long WIND_DEBOUNCE = 5;
const unsigned long WIFI_TIMEOUT = 15000;
const unsigned long RAIN_RESET_INTERVAL = 3600000;

DHT dht(DHT_PIN, DHT_TYPE);

// ========== PREMENNE PRE PRERUSENIA ==========
volatile unsigned int windSpeedCount = 0;
volatile unsigned int rainCount = 0;
volatile unsigned long lastRainTime = 0;
volatile unsigned long lastWindTime = 0;

// ========== CASOVACE ==========
unsigned long lastCalcTime = 0;
unsigned long lastRainReset = 0;

// ========== POSLEDNE PLATNE HODNOTY ==========
float lastValidTemp = 0;
float lastValidHum = 0;

// ========== PRERUSENIA ==========
void windSpeedISR() {
  unsigned long currentTime = millis();
  if (currentTime - lastWindTime > WIND_DEBOUNCE) {
    windSpeedCount++;
    lastWindTime = currentTime;
  }
}

void rainISR() {
  unsigned long currentTime = millis();
  if (currentTime - lastRainTime > RAIN_DEBOUNCE) {
    rainCount++;
    lastRainTime = currentTime;
  }
}

// ========== SMER VETRA ==========
String getWindDirection(int val) {
  const int thresholds[] = {100, 200, 300, 450, 580, 700, 800};
  const String directions[] = {
    "Zapad", "Juhovychod", "Vychod", "Juhozapad",
    "Juh", "Sever", "Severozapad", "Severovychod"
  };

  for (int i = 0; i < 7; i++) {
    if (val < thresholds[i]) return directions[i];
  }
  return directions[7];
}

// ========== WIFI PRIPOJENIE ==========
bool connectWiFi() {
  if (WiFi.status() == WL_CONNECTED) {
    return true;
  }

  Serial.print("Pripajam sa na WiFi");
  unsigned long startTime = millis();

  while (WiFi.begin(WIFI_SSID, WIFI_PASS) != WL_CONNECTED) {
    Serial.print(".");
    delay(1000);

    if (millis() - startTime > WIFI_TIMEOUT) {
      Serial.println("\nWiFi pripojenie zlyhalo - timeout!");
      return false;
    }
  }

  Serial.println("\nWiFi pripojene!");
  Serial.print("IP adresa: ");
  Serial.println(WiFi.localIP());
  return true;
}

// ========== ODOSLANIE DO FIREBASE ==========
void sendToFirebase(float teplota, float vlhkost, float rychlost, String smer, float zrazky) {
  if (!connectWiFi()) {
    Serial.println("Nemozno odoslat data - WiFi nepripojene.");
    return;
  }

  WiFiSSLClient wifi;
  HttpClient client = HttpClient(wifi, FIREBASE_HOST, 443);
  client.setTimeout(10000);

  String jsonData = "{";
  jsonData += "\"teplota\":" + String(teplota, 1) + ",";
  jsonData += "\"vlhkost\":" + String(vlhkost, 1) + ",";
  jsonData += "\"rychlost_vetra\":" + String(rychlost, 1) + ",";
  jsonData += "\"smer_vetra\":\"" + smer + "\",";
  jsonData += "\"zrazky\":" + String(zrazky, 2);
  jsonData += "}";

  Serial.println("Odosielam do Firebase...");

  client.beginRequest();
  client.put("/meteostanica/aktualne.json");
  client.sendHeader("Content-Type", "application/json");
  client.sendHeader("Content-Length", jsonData.length());
  client.beginBody();
  client.print(jsonData);
  client.endRequest();

  int statusCode = client.responseStatusCode();
  Serial.print("Status kod: ");
  Serial.println(statusCode);

  client.stop();
  delay(500);
}

// ========== SETUP ==========
void setup() {
  Serial.begin(9600);

  pinMode(RAIN_PIN, INPUT_PULLUP);
  pinMode(WIND_SPEED_PIN, INPUT_PULLUP);

  attachInterrupt(digitalPinToInterrupt(RAIN_PIN), rainISR, FALLING);
  attachInterrupt(digitalPinToInterrupt(WIND_SPEED_PIN), windSpeedISR, FALLING);

  dht.begin();
  connectWiFi();

  lastCalcTime = millis();
  lastRainReset = millis();
}

// ========== HLAVNA SLUCKA ==========
void loop() {
  unsigned long currentTime = millis();
  unsigned long elapsed = currentTime - lastCalcTime;

  if (currentTime - lastRainReset >= RAIN_RESET_INTERVAL) {
    rainCount = 0;
    lastRainReset = currentTime;
    Serial.println("Zrazky resetovane (hodinovy reset).");
  }

  if (elapsed >= MEASURE_INTERVAL) {
    float rychlost = (windSpeedCount / 2.0) / (elapsed / 1000.0) * 2.4;
    windSpeedCount = 0;
    lastCalcTime = currentTime;

    float teplota = dht.readTemperature();
    float vlhkost = dht.readHumidity();

    if (isnan(teplota) || isnan(vlhkost)) {
      Serial.println("Chyba citania DHT11 - pouzivam posledne platne hodnoty.");
      teplota = lastValidTemp;
      vlhkost = lastValidHum;
    } else {
      lastValidTemp = teplota;
      lastValidHum = vlhkost;
    }

    int analogVal = analogRead(WIND_DIR_PIN);
    String smer = getWindDirection(analogVal);

    float zrazky = rainCount * 0.2794;

    Serial.println("==================");
    Serial.print("Teplota: "); Serial.print(teplota); Serial.println(" C");
    Serial.print("Vlhkost: "); Serial.print(vlhkost); Serial.println(" %");
    Serial.print("Rychlost vetra: "); Serial.print(rychlost); Serial.println(" km/h");
    Serial.print("Smer vetra: "); Serial.print(analogVal); Serial.print(" = "); Serial.println(smer);
    Serial.print("Zrazky: "); Serial.print(zrazky); Serial.println(" mm");
    Serial.println("==================");

    sendToFirebase(teplota, vlhkost, rychlost, smer, zrazky);
  }
}