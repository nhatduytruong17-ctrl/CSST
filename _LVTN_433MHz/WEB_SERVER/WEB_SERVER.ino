#include <Wire.h>
#include <SPI.h>
#include <LoRa.h>
#include <LiquidCrystal_I2C.h>
#include <WiFi.h>
#include <WebServer.h>

// LCD I2C (20x4, đổi địa chỉ nếu cần: 0x27 hoặc 0x3F)
LiquidCrystal_I2C lcd(0x27, 20, 4);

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
#define BPM_MIN 50
#define BPM_MAX 120
#define SPO2_MIN 90        // dưới 90% coi là nguy hiểm
#define RSSI_THRESHOLD -90
#define TEMP_MAX 38.0 //> 38 coi như sốt

#define TIMEOUT_NO_SIGNAL 30000 // 30s không nhận thì báo mất tín hiệu

// ===== Cấu trúc dữ liệu =====
struct DeviceData {
  String id;
  int bpm;
  int spo2;
  int rssi;
  bool alert;
  float tempObj;
  unsigned long lastPacketTime;
};

DeviceData dev1 = {"1", -1, -1, 0, false, 0};
DeviceData dev2 = {"2", -1, -1, 0, false, 0};

// ===== Biến buzzer =====
bool beepState = false;
unsigned long lastBeepTime = 0;

// ===== Hàm cập nhật thiết bị =====
void updateDevice(DeviceData &dev, int bpm, int spo2, int rssi, float tempObj) {
  dev.bpm = bpm;
  dev.spo2 = spo2;
  dev.rssi = rssi;
  dev.tempObj = tempObj;
  dev.lastPacketTime = millis();

  // Kiểm tra cảnh báo
  if ((bpm != -1 && (bpm < BPM_MIN || bpm > BPM_MAX)) ||
      (spo2 != -1 && spo2 < SPO2_MIN) ||
      (tempObj != -1 && tempObj > TEMP_MAX) ||
      rssi < RSSI_THRESHOLD) {
    dev.alert = true;
  } else {
    dev.alert = false;
  }
}

// ===== Hiển thị LCD =====
void displayDevices() {
  unsigned long now = millis();

  // Thiết bị 1
  lcd.setCursor(0, 0);
if (now - dev1.lastPacketTime > TIMEOUT_NO_SIGNAL) {
  lcd.print("M:1 LOST SIGNAL     ");
  lcd.setCursor(0, 1);
  lcd.print("                   "); // xóa dòng dưới
} else {
  lcd.print("M:1 BPM:");
  lcd.print(dev1.bpm);
  lcd.print(" SpO2: ");
  lcd.print(dev1.spo2);

  if (dev1.alert) {
    lcd.print(" ALERT");
    lcd.setCursor(0, 1);
    lcd.print("Temp:");
    lcd.print(dev1.tempObj, 1);
    lcd.print("C               ");  // chỉ hiển thị nhiệt độ
  } else {
    //lcd.print(" OK   ");
    lcd.setCursor(0, 1);
    lcd.print("RSSI:");
    lcd.print(dev1.rssi);
    lcd.print("dBm T:");
    lcd.print(dev1.tempObj, 1);
    lcd.print("C               ");
  }
}

  // Thiết bị 2
  lcd.setCursor(0, 2);
if (now - dev2.lastPacketTime > TIMEOUT_NO_SIGNAL) {
  lcd.print("M:2 LOST SIGNAL     ");
  lcd.setCursor(0, 3);
  lcd.print("                   "); // xóa dòng dưới
} else {
  lcd.print("M:2 BPM:");
  lcd.print(dev2.bpm);
  lcd.print(" SpO2: ");
  lcd.print(dev2.spo2);

  if (dev2.alert) {
    lcd.print(" ALERT");
    lcd.setCursor(0, 3);
    lcd.print("Temp:");
    lcd.print(dev2.tempObj, 1);
    lcd.print("C               ");  // chỉ hiển thị nhiệt độ
  } else {
    //lcd.print(" OK   ");
    lcd.setCursor(0, 3);
    lcd.print("RSSI:");
    lcd.print(dev2.rssi);
    lcd.print("dBm T:");
    lcd.print(dev2.tempObj, 1);
    lcd.print("C               ");
  }
}
}

//Thông tin WiFi
const char* ssid = "OPPO A15s";
const char* password = "nhatduy@2003";

//WebServer chạy port 80
WebServer server(80);

//Trang Web hiển thị dữ liệu
String generateHTML() {
  String html = "<!DOCTYPE html><html>";
  html += "<head><meta charset='UTF-8'><title>LoRa Monitor</title>";
  html += "<meta http-equiv='refresh' content='30'>"; //auto reload mỗi 3s
  html += "<style>body{font-family:Arial; text-align:center;} table{margin:auto; border-collapse:collapse;} td,th{border:1px solid black; padding:8px;}</style>";
  html += "</head><body>";
  html += "<h2>LoRa Monitoring</h2>";
  html += "<table>";
  html += "<tr><th>Device</th><th>BPM</th><th>SpO2</th><th>Temp</th><th>RSSI</th><th>Status</th></tr>";

  // Dev1
  html += "<tr><td>1</td>";
  html += "<td>" + String(dev1.bpm) + "</td>";
  html += "<td>" + String(dev1.spo2) + "%</td>";
  html += "<td>" + String(dev1.tempObj, 1) + "C</td>";
  html += "<td>" + String(dev1.rssi) + "dBm</td>";
  if (millis() - dev1.lastPacketTime > TIMEOUT_NO_SIGNAL) html += "<td style='color:red'>LOST</td>";
  else if (dev1.alert) html += "<td style='color:red'>ALERT</td>";
  else html += "<td style='color:green'>OK</td>";
  html += "</tr>";

  // Dev2
  html += "<tr><td>2</td>";
  html += "<td>" + String(dev2.bpm) + "</td>";
  html += "<td>" + String(dev2.spo2) + "%</td>";
  html += "<td>" + String(dev2.tempObj, 1) + "C</td>";
  html += "<td>" + String(dev2.rssi) + "dBm</td>";
  if (millis() - dev2.lastPacketTime > TIMEOUT_NO_SIGNAL) html += "<td style='color:red'>LOST</td>";
  else if (dev2.alert) html += "<td style='color:red'>ALERT</td>";
  else html += "<td style='color:green'>OK</td>";
  html += "</tr>";

  html += "</table>";
  html += "</body><html>";
  return html;
}

//Xử lý request
void handleRoot() {
  server.send(200, "text/html", generateHTML());
}

void setup() {
  Serial.begin(115200);
  delay(1000);

  // LCD
  lcd.init();
  lcd.backlight();
  lcd.setCursor(0, 0); lcd.print("Khoi dong LoRa...");
  delay(2000);

  // Buzzer
  pinMode(BUZZER_PIN, OUTPUT);
  noTone(BUZZER_PIN);

  // LoRa
  SPI.begin(LORA_SCK, LORA_MISO, LORA_MOSI, LORA_NSS);
  LoRa.setPins(LORA_NSS, LORA_RST, LORA_DIO0);
  if (!LoRa.begin(LORA_FREQ)) {
    lcd.setCursor(0, 2); lcd.print("Loi LoRa!");
    while (true);
  }

  lcd.clear();

  //Kết nối WiFi
  WiFi.begin(ssid, password);
  lcd.setCursor(0, 2); lcd.print("Dang ket noi WiFi...");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  lcd.setCursor(0, 2); lcd.print("WiFi OK: ");
  lcd.setCursor(0, 3); lcd.print(WiFi.localIP().toString());
  delay(2000);

  //Web server
  server.on("/", handleRoot);
  server.begin();
  Serial.println("Web server started!");
  Serial.println ("IP: " + WiFi.localIP().toString());
}

void loop() {

  //Xử lý request web
  server.handleClient();

  int packetSize = LoRa.parsePacket();
  if (packetSize) {
    String msg = "";
    while (LoRa.available()) {
      msg += (char)LoRa.read();
    }
    int rssi = LoRa.packetRssi();

    Serial.println("Nhan: " + msg);
    Serial.println("RSSI: " + String(rssi));

    // ===== Parse ID =====
    String id = "";
    int idIndex = msg.indexOf("M:");
    if (idIndex != -1) {
      int spaceAfterID = msg.indexOf(" ", idIndex);
      if (spaceAfterID != -1) {
        id = msg.substring(idIndex + 2, spaceAfterID);
      }
    }

    // ===== Parse BPM =====
    int bpm = -1;
    int bpmIndex = msg.indexOf("BPM:");
    if (bpmIndex != -1) {
      int start = bpmIndex + 4;
      int end = msg.indexOf(" ", start);
      if (end != -1) {
        bpm = msg.substring(start, end).toInt();
      }
    }

    // ===== Parse SpO2 =====
    int spo2 = -1;
    int spo2Index = msg.indexOf("SpO2:");
    if (spo2Index != -1) {
      int start = spo2Index + 5;
      int end = msg.indexOf("%", start);
      if (end != -1) {
        spo2 = msg.substring(start, end).toInt();
      }
    }

    //Parse TempObj
    float tempObj = -1;
    int tIndex = msg.indexOf("TempObj:");
    if (tIndex != -1) {
      int start = tIndex + 8;
      int end = msg.indexOf("C", start);
      if (end != -1) {
        tempObj = msg.substring(start, end).toFloat();
      }
    }

    // Cập nhật đúng thiết bị
    if (id == "1") updateDevice(dev1, bpm, spo2, rssi, tempObj);
    else if (id == "2") updateDevice(dev2, bpm, spo2, rssi, tempObj);
  }

  // Hiển thị LCD
  displayDevices();

  // Kiểm tra cảnh báo cho bất kỳ thiết bị nào
  bool anyAlert = false;
  unsigned long now = millis();
  if ((dev1.alert && now - dev1.lastPacketTime <= TIMEOUT_NO_SIGNAL) ||
      (dev2.alert && now - dev2.lastPacketTime <= TIMEOUT_NO_SIGNAL)) {
    anyAlert = true;
  }

  // Buzzer bíp ngắt quãng
  if (anyAlert) {
    if (millis() - lastBeepTime >= 300) {
      lastBeepTime = millis();
      beepState = !beepState;
      if (beepState) tone(BUZZER_PIN, 2500);
      else noTone(BUZZER_PIN);
    }
  } else {
    noTone(BUZZER_PIN);
  }
}
