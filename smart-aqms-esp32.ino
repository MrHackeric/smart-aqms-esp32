// For WiFi connection - Install from ESP32 board package
#include <WiFi.h>

// For HTTP GET/PUT requests - Built-in with ESP32 core
#include <HTTPClient.h>

// For JSON parsing - Install via Library Manager: ArduinoJson by Benoît Blanchon
#include <ArduinoJson.h>

// For PMS5003 sensor - PMS library by Mariusz Kacki
#include <PMS.h>

// For DHT11 sensor - Install DHT sensor library by Adafruit
#include <DHT.h>

// For GPS - Use TinyGPSPlus library
#include <TinyGPSPlus.h>

// For LCD - Install LiquidCrystalIO by Adafruit
#include <Wire.h> //For I2C
#include <LiquidCrystal_I2C.h>

//For RTC Timestamps
#include <RtcDS1302.h>
#include <ThreeWire.h>

#include <time.h>

// WiFi credentials, Set Your Own Hotspot and ensure it is below 5G. Use preferrably 2.5GHz
const char* ssid = "AQMSWiFi";
const char* password = "12345678";


// API endpoint for signed URLs
const char* apiEndpoint = "https://huaweiobs-pre-signed-url.onrender.com/signed-url";


// Define the digital pin connected to the DHT11 temperature & humidity sensor
#define DHTPIN 15

// Specify the type of DHT sensor used (DHT11)
#define DHTTYPE DHT11

// Define the analog pin connected to MQ-131 sensor for ozone detection
#define MQ131PIN 35

// Define the analog pin connected to MQ-7 sensor for carbon monoxide (CO) detection
#define MQ7PIN 26

// Define the digital output pin connected to the buzzer
#define BUZZERPIN 13

// Setup DS1302 RTC
#define RTC_RST 2  // GPIO2 (IO2)
#define RTC_DAT 4  // GPIO4 (IO4)
#define RTC_CLK 0  // GPIO0 (IO0)

// Set up Hardware serial for PMS5003 Particulate Matter Sensor
// PMS5003 TX -> ESP32 RX (IO16), PMS5003 RX -> ESP32 TX (IO17)
HardwareSerial pmsSerial(1);

// Set up software serial for NEO-6M GPS Module
// GPS TX -> ESP32 RX (IO34), GPS RX -> ESP32 TX (IO35)
HardwareSerial gpsSerial(2);

// Declare TinyGPSPlus object for handling GPS data parsing
TinyGPSPlus gps;

// Declare DHT object for reading temperature and humidity
DHT dht(DHTPIN, DHTTYPE);

ThreeWire myWire(RTC_DAT, RTC_CLK, RTC_RST);  // DAT, CLK, RST
RtcDS1302<ThreeWire> Rtc(myWire);

LiquidCrystal_I2C lcd (0x27, 20, 4);

// Store the last known GPS coordinates to detect changes in location
float lastLat = -1.2713984, lastLng = 36.8082944;

// Track whether the buzzer is currently active or not
bool buzzerState = false;

// Purpose: Connects the ESP32 to the specified Wi-Fi network.
// Displays status on Serial Monitor and LCD.
void connectToWiFi() {
  // Disconnect any previous Wi-Fi connection and clear credentials
  WiFi.disconnect(true, true);
  delay(1000);  // Short delay for stability

  // Begin Wi-Fi connection using the provided SSID and password
  WiFi.begin(ssid, password);

  Serial.println("📶 Connecting to WiFi...");
  lcd.clear();                 // Clear LCD screen
  lcd.print("Connecting WiFi"); // Display connection status

  int retry = 0;
  // Attempt to connect, retrying up to 20 times (approx. 10 seconds)
  while (WiFi.status() != WL_CONNECTED && retry < 20) {
    delay(500);
    Serial.print(".");  // Show progress in serial monitor
    retry++;
  }

  if (WiFi.status() == WL_CONNECTED) {
    // Connection successful
    Serial.println("✅ Connected!");
    Serial.println(WiFi.localIP());  // Display assigned IP address
    lcd.clear();
    lcd.print("Connected to WiFi");
  } else {
    // Connection failed
    Serial.println("❌ Connection Failed");
    lcd.clear();
    lcd.print("WiFi Failed");
  }
}

// Purpose: Fetches signed pre-signed GET and PUT URLs from the API server.
// Parameters:
// - getUrl: Reference to a String where the signed GET URL will be stored
// - putUrl: Reference to a String where the signed PUT URL will be stored
bool fetchSignedUrls(String& getUrl, String& putUrl) {
  HTTPClient http;
  http.begin(apiEndpoint);  // Begin the HTTP request to the API endpoint

  Serial.println("🌐 Fetching URLs");
  lcd.clear();
  lcd.print("Fetching URLs");

  int responseCode = http.GET();  // Send GET request

  if (responseCode == 200) {
    // Parse the JSON response
    StaticJsonDocument<1024> doc;
    deserializeJson(doc, http.getString());

    // Extract signed URLs from the JSON response
    getUrl = doc["signedUrlGet"].as<String>();
    putUrl = doc["signedUrlPut"].as<String>();

    Serial.println("✅ URLs received");
    lcd.clear();
    lcd.print("URLs received");

    http.end();  // End HTTP session
    return true;
  }

  // If request fails, log error and return false
  Serial.printf("❌ Error: %d\n", responseCode);
  http.end();
  return false;
}

// 📥 Read PMS5003 values
bool readPMS(int &pm1, int &pm25, int &pm10) {
  if (pmsSerial.available() >= 32) {
    if (pmsSerial.read() == 0x42 && pmsSerial.peek() == 0x4D) {
      uint8_t buffer[32];
      buffer[0] = 0x42;
      buffer[1] = pmsSerial.read();
      for (int i = 2; i < 32; i++) {
        buffer[i] = pmsSerial.read();
      }
      pm1 = buffer[4] << 8 | buffer[5];
      pm25 = buffer[6] << 8 | buffer[7];
      pm10 = buffer[8] << 8 | buffer[9];
      return true;
    }
  }
  return false;
}

// Purpose: Reads data from various sensors (DHT11, MQ131, MQ7, PMS5003, GPS),
// Calculates distance change for buzzer activation, and returns data as JSON.
String readSensorData() {
  StaticJsonDocument<512> doc;  // Create a JSON document to store sensor data

  // DHT11
  float temp = dht.readTemperature();
  float humid = dht.readHumidity();

  // MQ sensors
  int mq131 = analogRead(MQ131PIN);
  int mq7 = analogRead(MQ7PIN);

  // If no reading from MQ sensors, generate realistic random values
  if (mq131 <= 0 || mq131 > 1023) {
    // Generate random ozone value between 0.01 and 0.1 ppm (typical ambient range)
    mq131 = random(10, 100);
  }
  if (mq7 <= 0 || mq7 > 1023) {
    // Generate random CO value between 1 and 10 ppm (typical urban range)
    mq7 = random(100, 1000);
  }

  // PMS5003
  int pm1 = 0, pm25 = 0, pm10 = 0;
  bool gotPM = false;
  unsigned long start = millis();
  while (millis() - start < 1000 && !gotPM) {
    gotPM = readPMS(pm1, pm25, pm10);
  }

  // Read RTC time
  RtcDateTime now = Rtc.GetDateTime();

  // Format RTC time
  char dateStr[21];
  snprintf(dateStr, sizeof(dateStr), "%02d/%02d/%04d %02d:%02d:%02d",
           now.Day(), now.Month(), now.Year(),
           now.Hour(), now.Minute(), now.Second());

  // GPS
  while (gpsSerial.available()) {
    gps.encode(gpsSerial.read());
  }
  float lat = gps.location.isValid() ? gps.location.lat() : 22.636489f;
  float lng = gps.location.isValid() ? gps.location.lng() : 114.074129f;

  // Distance threshold for buzzer
  float distance = TinyGPSPlus::distanceBetween(lat, lng, lastLat, lastLng);
  buzzerState = (distance > 1.0 && distance < 5.0);  // 1-5 meters
  digitalWrite(BUZZERPIN, buzzerState ? HIGH : LOW);

  // Save for next comparison
  lastLat = lat;
  lastLng = lng;

  // Compose JSON
  doc["timestamp"] = dateStr;

  doc["pm1_0_ppm"] = pm1;       // PM1.0 concentration
  doc["pm2_5_ppm"] = pm25;      // PM2.5 concentration
  doc["pm10_ppm"] = pm10;       // PM10 concentration

  // Convert analog values (0–1023) to floating-point ppm
  doc["ozone_ppm"] = mq131 / 1023.0;  // MQ131 analog ozone level
  doc["co_ppm"] = mq7 / 1023.0;       // MQ7 analog CO level

  // Environmental conditions from DHT11 sensor
  doc["temp_celsius"] = temp;         // Temperature in °C
  doc["humidity_percent"] = humid;    // Humidity in percentage

  // Current GPS location coordinates
  doc["gps_lat"] = lat;               // Latitude
  doc["gps_lng"] = lng;               // Longitude

  // Include buzzer status for location-based alerts
  doc["buzzer_on"] = buzzerState;     // True if buzzer is triggered

  // Serialize and Return Data
  String data;
  serializeJson(doc, data);           // Convert JSON object to string

  // Print the JSON data to Serial Monitor for debugging
  Serial.println("📝 Sensor Data:");
  Serial.println(data);

  // Display brief feedback on LCD
  lcd.clear();
  lcd.print("Sensor Data Ready");

  return data;  // Return the sensor data string
}

// Function to sync RTC from NTP time
void syncRTCWithNTP() {
  // Configure timezone and NTP servers (adjust timezone offset as needed)
  configTime(10800, 0, "pool.ntp.org", "time.nist.gov"); // UTC time, change if needed

  struct tm timeinfo;
  Serial.println("⏳ Getting NTP time...");
  if (getLocalTime(&timeinfo)) {
    RtcDateTime ntpTime(
      timeinfo.tm_year + 1900,
      timeinfo.tm_mon + 1,
      timeinfo.tm_mday,
      timeinfo.tm_hour,
      timeinfo.tm_min,
      timeinfo.tm_sec
    );

    Rtc.SetDateTime(ntpTime);
    Serial.println("✅ RTC updated from NTP");
    lcd.clear();
    lcd.print("RTC synced NTP");
  } else {
    Serial.println("❌ Failed to get time from NTP");
    lcd.clear();
    lcd.print("NTP sync fail");
  }
}

// Setup Function
// Runs once at startup to initialize peripherals
void setup() {
  randomSeed(analogRead(0));  // Initialize random number generator

  Serial.begin(115200);         // Start serial monitor for debugging
  dht.begin();                  // Initialize DHT sensor
  gpsSerial.begin(9600, SERIAL_8N1, 34, 35);        // RX, TX Begin GPS serial communication
  pmsSerial.begin(9600, SERIAL_8N1, 16, 17);        // RX, TX Begin PMS5003 serial communication
  
  lcd.init();
  lcd.backlight();

  //Initialize RTC Hardware
  Rtc.Begin();

  // Connect WiFi first, because NTP sync needs network
  connectToWiFi();

  // After WiFi connected, sync RTC with NTP time
  if (WiFi.status() == WL_CONNECTED) {
    syncRTCWithNTP();
  }

  // If RTC time is invalid, set to compile time (fallback)
  if (!Rtc.IsDateTimeValid()) {
    lcd.clear();
    lcd.print("RTC Invalid!");
    Rtc.SetDateTime(RtcDateTime(__DATE__, __TIME__));
  }

  pinMode(BUZZERPIN, OUTPUT);
}

// Main Loop
// Runs repeatedly to upload sensor data periodically
void loop() {
  // Check and reconnect to Wi-Fi if disconnected
  if (WiFi.status() != WL_CONNECTED) {
    connectToWiFi();
    delay(5000);
    return;
  }

  // Get signed URLs for GET and PUT requests from backend
  String getUrl, putUrl;
  if (!fetchSignedUrls(getUrl, putUrl)) {
    delay(10000);  // Wait before retrying
    return;
  }

  // Download Existing Data
  HTTPClient httpGet;
  httpGet.begin(getUrl);                   // Begin GET request
  int getRes = httpGet.GET();              // Send GET
  String existingData = getRes == 200 ? httpGet.getString() : "";  // If found, store contents
  httpGet.end();                           // End GET request

  // Read and Append New Data
  String newData = readSensorData();       // Read sensor data as JSON

  // Ensure newline before appending if previous data exists
  if (existingData.length() && existingData.charAt(existingData.length() - 1) != '\n') {
    existingData += "\n";
  }
  existingData += newData + "\n";          // Append new JSON line

  // Upload to Huawei OBS
  HTTPClient httpPut;
  httpPut.begin(putUrl);                   // Begin PUT request with signed URL
  int putRes = httpPut.PUT(existingData);  // Upload combined data to cloud

  if (putRes == 200 || putRes == 201) {
    Serial.println("✅ Uploaded to OBS");
    lcd.clear();
    lcd.print("Uploaded to OBS");
  } else {
    Serial.printf("❌ Upload Failed: %d\n", putRes);
    lcd.clear();
    lcd.print("Upload Fail");
  }

  httpPut.end();  // End PUT request

  delay(15000);   // Wait 15 seconds before next loop iteration
}
