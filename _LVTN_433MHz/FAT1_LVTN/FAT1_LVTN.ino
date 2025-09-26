#include <Wire.h>
#include "MAX30105.h"
#include "heartRate.h"
#include "spo2_algorithm.h"
#include <SPI.h>
#include <LoRa.h>
#include <Adafruit_MLX90614.h>
#include "esp_sleep.h"
#include <ArduinoJson.h>

// Cảm biến MAX30102
MAX30105 particleSensor;

// Cảm biến MLX90614
Adafruit_MLX90614 mlx = Adafruit_MLX90614();

// ==== Biến SpO₂ (thuật toán Maxim) ====
#define BUFFER_SIZE 100
uint32_t irBuffer[BUFFER_SIZE];
uint32_t redBuffer[BUFFER_SIZE];
int bufferLength = BUFFER_SIZE;
int sampleIndex = 0;

int32_t spo2;          
int8_t validSpO2;      
int32_t heartRate_alg; 
int8_t validHeartRate; 

// ==== Biến tính BPM (median RR + EMA) ====
#define RR_SIZE 8
unsigned long rrBuffer[RR_SIZE];
byte rrIndex = 0;
byte rrCount = 0;

float displayBPM = 0.0;
const float EMA_ALPHA = 0.25;

const unsigned long RR_MIN = 273;   
const unsigned long RR_MAX = 2000;  
const long IR_MIN_THRESHOLD = 5000; // ngưỡng nhận ngón tay

//ID thiết bị
#define DEVICE_ID 1

//Chân LoRa
#define LORA_SCK 4
#define LORA_MISO 5
#define LORA_MOSI 6
#define LORA_NSS 7
#define LORA_RST 10
#define LORA_DIO0 20
#define LORA_FREQ 433E6

// ==== Hàm tính median ====
unsigned long medianRR(unsigned long *arr, byte count) {
  unsigned long tmp[RR_SIZE];
  for (byte i = 0; i < count; i++) tmp[i] = arr[i];
  for (byte i = 1; i < count; i++) {
    unsigned long key = tmp[i];
    int j = i - 1;
    while (j >= 0 && tmp[j] > key) {
      tmp[j + 1] = tmp[j];
      j--;
    }
    tmp[j + 1] = key;
  }
  if (count % 2 == 1) return tmp[count/2];
  else return (tmp[count/2 - 1] + tmp[count/2]) / 2;
}

// ==== Xử lý beat và hiển thị BPM (EMA) ====
void processBeatAndDisplay(long irValue) {
  static unsigned long lastBeatTime = 0;

  if (irValue < IR_MIN_THRESHOLD) return;

  if (checkForBeat(irValue)) {
    unsigned long now = millis();
    if (lastBeatTime != 0) {
      unsigned long rr = now - lastBeatTime;

      if (rr >= RR_MIN && rr <= RR_MAX) {
        rrBuffer[rrIndex++] = rr;
        rrIndex %= RR_SIZE;
        if (rrCount < RR_SIZE) rrCount++;

        if (rrCount >= 3) {
          unsigned long median_rr = medianRR(rrBuffer, rrCount);
          float newBPM = 60000.0f / (float)median_rr;

          if (displayBPM <= 0.01) displayBPM = newBPM;
          else displayBPM = EMA_ALPHA * newBPM + (1.0 - EMA_ALPHA) * displayBPM;
        }
      }
    }
    lastBeatTime = now;
  }
}

//Bộ đếm thgian
unsigned long sendOffset = 0;

// =================== SETUP ===================
void setup() {
  Serial.begin(115200);
  
  //Radom seed dựa trên ADC noise
  randomSeed(analogRead(0));

  //offset ban đầu 0-2000ms
  sendOffset = random(0, 2000);

  if (!particleSensor.begin(Wire, I2C_SPEED_STANDARD)) {
    Serial.println("Sensor error!");
    while (true);
  }

  // Cấu hình MAX30102
  particleSensor.setup();
  particleSensor.setPulseAmplitudeRed(0x1F);
  particleSensor.setPulseAmplitudeIR(0x1F);
  particleSensor.setPulseAmplitudeGreen(0);
  
  //Cấu hình MLX90614
  if (!mlx.begin()) {
    Serial.println("MLX90614 not found!");
    while(1);
  }
  Serial.println("MLX90614 init OK");

  //Cấu hình LoRa
  SPI.begin(LORA_SCK, LORA_MISO, LORA_MOSI, LORA_NSS);
  LoRa.setPins(LORA_NSS, LORA_RST, LORA_DIO0);
  if (!LoRa.begin(LORA_FREQ)) {
    Serial.println("LoRa init failed!");
    while(1);
  }
  Serial.println("LoRa init OK");
}

//Hàm tính trung bình trượt
#define AVG_SIZE 5
int spo2Buffer[AVG_SIZE];
float tempObjBuffer[AVG_SIZE];
float tempAmbBuffer[AVG_SIZE];
byte avgIndex = 0;
byte avgCount = 0;

int getAvgSpO2() {
  if (avgCount == 0) return 0;
  long sum = 0;
  for (byte i = 0; i < avgCount; i++) sum += spo2Buffer[i];
  return sum / avgCount;
}

float getAvgTemp(float *buf) {
  if (avgCount == 0) return 0;
  float sum = 0;
  for (byte i = 0; i < avgCount; i++) sum += buf[i];
  return sum / avgCount;
}

// =================== LOOP ===================
void loop() {
  static unsigned long lastSend = 0;
  static unsigned long lastActiveTime = 0;
  static bool hasFinger = false;

  long redValue = particleSensor.getRed();
  long irValue  = particleSensor.getIR();

  if (irValue > IR_MIN_THRESHOLD) {
    hasFinger = true;
    lastActiveTime = millis();

    // --- BPM (EMA median) ---
    processBeatAndDisplay(irValue);

    // --- SpO₂ dùng thuật toán Maxim ---
    irBuffer[sampleIndex] = irValue;
    redBuffer[sampleIndex] = redValue;
    sampleIndex++;

    if (sampleIndex >= BUFFER_SIZE) {
      maxim_heart_rate_and_oxygen_saturation(
        irBuffer, bufferLength,
        redBuffer,
        &spo2, &validSpO2,
        &heartRate_alg, &validHeartRate
      );

      // Đọc nhiệt độ GY-906
      double tempObj = mlx.readObjectTempC();
      double tempAmb = mlx.readAmbientTempC();

      // Cập nhật buffer trung bình
      if (validSpO2) spo2Buffer[avgIndex] = spo2;
      else spo2Buffer[avgIndex] = 0;
      tempObjBuffer[avgIndex] = tempObj;
      tempAmbBuffer[avgIndex] = tempAmb;

      avgIndex = (avgIndex + 1) % AVG_SIZE;
      if (avgCount < AVG_SIZE) avgCount++;

      sampleIndex = 0; // reset buffer
    }

    // ==== GỬI LORA MỖI 5 GIÂY NẾU DỮ LIỆU VALID ====
    if (millis() - lastSend >= 5000 + sendOffset) {
      int avgSpO2 = getAvgSpO2();
      float avgTempObj = getAvgTemp(tempObjBuffer);

      #include <ArduinoJson.h>
// ... trong loop() khi chuẩn bị gửi:

// tính avgSpO2, avgTempObj như cũ
if ((int)(displayBPM + 0.5) > 0 && avgSpO2 > 0) {
  StaticJsonDocument<128> jdoc;
  jdoc["id"] = DEVICE_ID;                       // giữ dạng số để dễ parse
  jdoc["bpm"] = (int)(displayBPM + 0.5);
  jdoc["spo2"] = avgSpO2;
  jdoc["temp"] = avgTempObj;                    // gửi float đúng kiểu

  String jsonMsg;
  serializeJson(jdoc, jsonMsg);

  LoRa.beginPacket();
  LoRa.print(jsonMsg);
  LoRa.endPacket();

  Serial.println("Gui JSON -> " + jsonMsg);
}

      lastSend = millis();
      sendOffset = random(0, 1000); // tạo offset mới cho lần gửi sau
    }
  }
  else {
    hasFinger = false;
  }

  // ==== Nếu không có tay trong 10s -> deep sleep 5s ====
  if (!hasFinger && millis() - lastActiveTime > 10000) {
    Serial.println("⚡ Không phát hiện ngón tay -> Deep Sleep 5s");
    esp_sleep_enable_timer_wakeup(5 * 1000000);
    esp_deep_sleep_start();
  }

  delay(20); // ~50Hz
}
