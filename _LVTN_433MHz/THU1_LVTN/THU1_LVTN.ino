#include <Wire.h>
#include <SPI.h>
#include <LoRa.h>
#include <LiquidCrystal_I2C.h>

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

/*DeviceData dev1 = {"1", -1, -1, 0, false, 0};
DeviceData dev2 = {"2", -1, -1, 0, false, 0};*/

#define MAX_DEVICES 5
DeviceData devices[MAX_DEVICES];
int deviceCount = 0;

// ===== Biến buzzer =====
bool beepState = false;
unsigned long lastBeepTime = 0;

//Cuộn trang
int currentPage = 0;
unsigned long lastScroll = 0;
#define SCROLL_INTERVAL 5000 //5000ms đổi trang

//Hàm tìm & thêm thiết bị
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
    return &devices[deviceCount++];
  }
  return NULL; //dy962 thì bỏ qua
}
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

  //Đổi trang mỗi SCROLL_INTERVAL
  if (now - lastScroll > SCROLL_INTERVAL) {
    lastScroll = now;
    currentPage++;
    if (currentPage * 2 >= deviceCount) currentPage = 0;
  }

  //lcd.clear();
  for (int i = 0; i < 2; i++) { //2 thiết bị mỗi trang
  int idx = currentPage * 2 + i;
  if (idx >= deviceCount) break;

  DeviceData &d = devices[idx];
  int row = i * 2;

  if (now - d.lastPacketTime > TIMEOUT_NO_SIGNAL) {
    lcd.setCursor(0, row); lcd.print("M:" + d.id + " LOST SIGNAL      ");
    lcd.setCursor(0, row+1); lcd.print("                      ");
  } else {
    lcd.setCursor(0, row);
    lcd.print("M:" + d.id + " BPM:" + String(d.bpm) + " SpO2:" + String(d.spo2) + "%");
    lcd.setCursor(0, row+1);
    lcd.print("RSSI:" + String(d.rssi) + "dBm T:" + String(d.tempObj,1) + "C ");
    }
  }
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
}

void loop() {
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
    DeviceData* dev = getDevice(id);
    if (dev != NULL) {
      updateDevice(*dev, bpm, spo2, rssi, tempObj);
    }
  }

  // Hiển thị LCD
  displayDevices();

  // Kiểm tra cảnh báo cho bất kỳ thiết bị nào
  bool anyAlert = false;
  unsigned long now = millis();
  for (int i = 0; i < deviceCount; i++) {
    if ((devices[i].alert && now - devices[i].lastPacketTime <= TIMEOUT_NO_SIGNAL) ||
        (now - devices[i].lastPacketTime > TIMEOUT_NO_SIGNAL)) {
      anyAlert = true;
      break;
    }
  }

  // Buzzer bíp ngắt quãng
  if (anyAlert) {
    if (millis() - lastBeepTime >= 300) {
      lastBeepTime = millis();
      beepState = !beepState;
      if (beepState) tone(BUZZER_PIN, 2000);
      else noTone(BUZZER_PIN);
    }
  } else {
    noTone(BUZZER_PIN);
  }
}
