#include <Wire.h>
#include <SPI.h>
#include <LoRa.h>
#include <LiquidCrystal_I2C.h>
#include <WiFi.h>
#include <Firebase_ESP_Client.h>
#include "addons/TokenHelper.h"
#include "addons/RTDBHelper.h"
#include <ArduinoJson.h>
#include "firebase.h"
#include <time.h>

// LCD I2C (20x4)
LiquidCrystal_I2C lcd(0x27, 20, 4);

//ID cho máy
#define RECEIVER_ID "R2" 

// LoRa chân
#define LORA_SCK 18
#define LORA_MISO 19
#define LORA_MOSI 23
#define LORA_NSS 5
#define LORA_RST 15
#define LORA_DIO0 2
#define LORA_FREQ 433E6  

// Buzzer
#define BUZZER_PIN 12

// Ngưỡng cảnh báo
#define BPM_MIN 60 //Ngưỡng dưới nhịp tim
#define BPM_MAX 120 //Ngưỡng trên nhịp tim
#define SPO2_MIN 90 //Ngưỡng dưới 90% sẽ báo
#define RSSI_THRESHOLD -90 //Ngưỡng dưới -90dBm sẽ báo
#define TEMP_MAX 38.0 //Nhịp độ từ 38.0*C trên lên sẽ báo
#define TIMEOUT_NO_SIGNAL 30000 //

FirebaseData fbdo;
FirebaseAuth auth;
FirebaseConfig config;

// ===== Cấu trúc dữ liệu =====
struct DeviceData {
  String id;
  int bpm;
  int spo2;
  int rssi;
  bool alert;
  float tempObj;
  unsigned long lastPacketTime;
  unsigned long lastUploadTime;
  String lastError;   // lưu loại lỗi để phân biệt buzzer
};

#define MAX_DEVICES 5
DeviceData devices[MAX_DEVICES];
int deviceCount = 0;

// ===== Buzzer =====
bool beepState = false;
unsigned long lastBeepTime = 0;

// Cuộn trang
int currentPage = 0;
unsigned long lastScroll = 0;
#define SCROLL_INTERVAL 5000
#define UPLOAD_INTERVAL 5000 // upload Firebase mỗi 5s

// Hàm tìm & thêm thiết bị
DeviceData* getDevice(String id) {
  for (int i = 0; i < deviceCount; i++) {
    if (devices[i].id == id) return &devices[i];
  }
  if (deviceCount < MAX_DEVICES) {
    devices[deviceCount].id = id;
    devices[deviceCount].bpm = -1;
    devices[deviceCount].spo2 = -1;
    devices[deviceCount].rssi = 0;
    devices[deviceCount].tempObj = 0;
    devices[deviceCount].lastPacketTime = 0;
    devices[deviceCount].alert = false;
    devices[deviceCount].lastError = "";
    devices[deviceCount].lastUploadTime = 0;
    return &devices[deviceCount++];
  }
  return NULL;
}

//Hàm lấy thgian
 String getTimestamp() {
  struct tm timeinfo;
  if (!getLocalTime(&timeinfo)) {
    return String(millis()); // fallback nếu chưa sync
  }
  char buffer[25];
  strftime(buffer, sizeof(buffer), "%Y-%m-%d %H:%M:%S", &timeinfo);
  return String(buffer);
}

// ===== Hàm update dữ liệu thiết bị =====
// ===== Hàm update dữ liệu thiết bị (Firebase chỉ lưu trong Receivers) =====
void updateDevice(DeviceData &dev, int bpm, int spo2, int rssi, float tempObj) {
  dev.bpm = bpm;
  dev.spo2 = spo2;
  dev.rssi = rssi;
  dev.tempObj = tempObj;
  dev.lastPacketTime = millis();
  dev.alert = false;
  dev.lastError = "";

  String status = "OK";

  // Kiểm tra lỗi
  if ((bpm != -1 && (bpm < BPM_MIN || bpm > BPM_MAX))) {
    dev.alert = true; dev.lastError = "BPM"; status = "Alert";
  } else if ((spo2 != -1 && spo2 < SPO2_MIN)) {
    dev.alert = true; dev.lastError = "SpO2"; status = "Alert";
  } else if ((tempObj != -1 && tempObj > TEMP_MAX)) {
    dev.alert = true; dev.lastError = "TEMP"; status = "Alert";
  } else if (rssi < RSSI_THRESHOLD) {
    dev.alert = true; dev.lastError = "RSSI"; status = "Alert";
  }

  // Nếu lâu không nhận gói tin thì coi như Offline
  if (millis() - dev.lastPacketTime > TIMEOUT_NO_SIGNAL) {
    status = "Offline";
  }

  // ===== Upload Firebase mỗi UPLOAD_INTERVAL =====
  if (Firebase.ready() && millis() - dev.lastUploadTime > UPLOAD_INTERVAL) {
    
    // Ghi dữ liệu hiện tại vào Receivers
    String currentPath = "/Receivers/" + String(RECEIVER_ID) + "/Devices/" + dev.id;
    FirebaseJson json;
    json.set("BPM", bpm);
    json.set("SpO2", spo2);
    json.set("Temp", tempObj);
    json.set("RSSI", rssi);
    json.set("Timestamp", getTimestamp());
    json.set("Status", status);

    if (Firebase.RTDB.setJSON(&fbdo, currentPath.c_str(), &json)) {
      Serial.println("Update OK -> " + currentPath + " Status:" + status);
    } else {
      Serial.println("Update FAIL -> " + fbdo.errorReason());
    }

    // Lưu log lịch sử
    String logPath = "/Receivers/" + String(RECEIVER_ID) + "/Logs/" + dev.id;
    if (Firebase.RTDB.pushJSON(&fbdo, logPath.c_str(), &json)) {
      Serial.println("Log saved OK");
    } else {
      Serial.println("Log save FAIL:" + fbdo.errorReason());
    }

    dev.lastUploadTime = millis();
  }
}

// ===== Hiển thị LCD =====
void displayDevices() {
  unsigned long now = millis();
  if (now - lastScroll > SCROLL_INTERVAL) {
    lastScroll = now;
    currentPage++;
    if (currentPage * 2 >= deviceCount) currentPage = 0;
    lcd.clear();
  }

  for (int i = 0; i < 2; i++) {
    int idx = currentPage * 2 + i;
    if (idx >= deviceCount) break;
    DeviceData &d = devices[idx];
    int row = i * 2;

    if (now - d.lastPacketTime > TIMEOUT_NO_SIGNAL) {
      lcd.setCursor(0, row); 
      lcd.print("M:" + d.id + " LOST SIGNAL ");
      lcd.setCursor(0, row+1); 
      lcd.print("                    ");  // clear dòng
    } else {
      String line1 = "M:" + d.id + " BPM:" + String(d.bpm) + " SpO2:" + String(d.spo2) + "%";
      String line2 = "RSSI:" + String(d.rssi) + "dBm T:" + String(d.tempObj,1) + "C";
      lcd.setCursor(0, row);
      lcd.print(line1.substring(0, 20));
      lcd.setCursor(0, row+1);
      lcd.print(line2.substring(0, 20));
    }
  }
}


// ===== Buzzer cảnh báo phân loại =====
void handleBuzzer() {
  bool anyAlert = false;
  String errorType = "";
  unsigned long now = millis();

  for (int i = 0; i < deviceCount; i++) {
    if ((devices[i].alert && now - devices[i].lastPacketTime <= TIMEOUT_NO_SIGNAL)) {
      anyAlert = true; errorType = devices[i].lastError; break;
    } else if (now - devices[i].lastPacketTime > TIMEOUT_NO_SIGNAL) {
      anyAlert = true; errorType = "SIGNAL"; break;
    }
  }

  if (anyAlert) {
    if (millis() - lastBeepTime >= 300) {
      lastBeepTime = millis();
      beepState = !beepState;
      if (beepState) {
        if (errorType == "BPM") tone(BUZZER_PIN, 1000);
        else if (errorType == "SpO2") tone(BUZZER_PIN, 1500);
        else if (errorType == "TEMP") tone(BUZZER_PIN, 2000);
        else if (errorType == "RSSI") tone(BUZZER_PIN, 2500);
        else if (errorType == "SIGNAL") tone(BUZZER_PIN, 500);
      } else noTone(BUZZER_PIN);
    }
  } else {
    noTone(BUZZER_PIN);
  }
}

void setup() {
  Serial.begin(115200);
  lcd.init();
  lcd.backlight();
  lcd.setCursor(0,0); lcd.print("Khoi dong LoRa...");
  delay(2000);

  pinMode(BUZZER_PIN, OUTPUT);
  noTone(BUZZER_PIN);

  SPI.begin(LORA_SCK, LORA_MISO, LORA_MOSI, LORA_NSS);
  LoRa.setPins(LORA_NSS, LORA_RST, LORA_DIO0);
  if (!LoRa.begin(LORA_FREQ)) {
    lcd.setCursor(0,2); lcd.print("Loi LoRa!");
    while (true);
  }

  //WiFi Connected
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  Serial.print("Dang ket noi WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    Serial.print(".");
    delay(500);
  }
  Serial.println(" OK!");

  //Đồng bộ NTP (UTC+7 cho VN)
  configTime(7* 3600, 0, "pool.ntp.org", "time.nist.gov");
  Serial.println("<<<Dang dong bo NTP>>>");
  delay(2000);

  config.api_key = API_KEY;
  config.database_url = DATABASE_URL;

  // Thử signUp
  if (Firebase.signUp(&config, &auth, FIREBASE_EMAIL, FIREBASE_PASSWORD)) {
    Serial.println("Firebase signUp OK");
  } else {
    if (config.signer.signupError.message == "EMAIL_EXISTS") {
      Serial.println("Email đã tồn tại -> dùng SignIn");
      auth.user.email = FIREBASE_EMAIL;
      auth.user.password = FIREBASE_PASSWORD;
    } else {
      Serial.printf("Firebase signUp Fail: %s\n", config.signer.signupError.message.c_str());
    }
  }

  Firebase.begin(&config, &auth);
  Firebase.reconnectWiFi(true);

  lcd.clear();
}

void loop() {
  int packetSize = LoRa.parsePacket();
  if (packetSize) {
    String msg = "";
    while (LoRa.available()) msg += (char)LoRa.read();
    int rssi = LoRa.packetRssi();
    Serial.println("Nhan: " + msg);

    // Parse JSON
    StaticJsonDocument<256> doc;
    DeserializationError error = deserializeJson(doc, msg);
    if (!error) {
      // ép id số thành chuỗi
      String id = String((int)doc["id"]);
      int bpm = doc["bpm"] | -1;
      int spo2 = doc["spo2"] | -1;

      float tempObj = -1;
      if (doc.containsKey("temp")) {
        tempObj = doc["temp"].as<float>();
      }

      DeviceData* dev = getDevice(id);
      if (dev != NULL) updateDevice(*dev, bpm, spo2, rssi, tempObj);

      // Debug Serial
      Serial.println("Nhan JSON -> ID:" + id +
                     " BPM:" + String(bpm) +
                     " SpO2:" + String(spo2) +
                     " Temp:" + String(tempObj,1));
    } else {
      Serial.println("JSON Parse fail");
    }
  }

  displayDevices();
  handleBuzzer();
}
