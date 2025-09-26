#include <WiFi.h>
#include <Firebase_ESP_Client.h>
#include "addons/TokenHelper.h"  // in thư viện có sẵn, để debug token
#include "addons/RTDBHelper.h"   // in thư viện có sẵn, để debug RTDB

#define WIFI_SSID "Cafe Ngoc Yen 3"
#define WIFI_PASSWORD "ngocyen2014"

#define API_KEY "AIzaSyBq3eonBWFIqqvA7mrfs9qEz3dHbiUUsJM"
#define DATABASE_URL "https://chi-so-sinh-ton-ngoai-troi-default-rtdb.asia-southeast1.firebasedatabase.app/"

// Thông tin Authentication (email/password)
#define USER_EMAIL "duy@esp32.com"
#define USER_PASSWORD "12345678"

FirebaseData fbdo;
FirebaseAuth auth;
FirebaseConfig config;

void setup() {
  Serial.begin(115200);

  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  Serial.print("Đang kết nối WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    Serial.print(".");
    delay(500);
  }
  Serial.println(" OK");

  // cấu hình Firebase
  config.api_key = API_KEY;
  config.database_url = DATABASE_URL;
  auth.user.email = USER_EMAIL;
  auth.user.password = USER_PASSWORD;

  Firebase.begin(&config, &auth);
  Firebase.reconnectWiFi(true);
}

void loop() {
  if (Firebase.ready()) {
    float hr = 75 + random(0, 10);
    if (Firebase.RTDB.setFloat(&fbdo, "/devices/esp32_1/heart_rate", hr)) {
      Serial.println("Gửi HR OK: " + String(hr));
    } else {
      Serial.println("Lỗi: " + fbdo.errorReason());
    }
    delay(5000);
  }
}
