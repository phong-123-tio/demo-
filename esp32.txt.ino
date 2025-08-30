#include <WiFi.h>
#include <PubSubClient.h>
#include <DHT.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>

// ====== Cấu hình WiFi & ThingsBoard ======
const char* ssid = "phong";           
const char* password = "20122004pp";     
const char* mqtt_server = "thingsboard.cloud";
const int mqtt_port = 1883;
const char* token = "EdqvAGzFXzHeIXmJDMBm";   

WiFiClient espClient;
PubSubClient client(espClient);

// ====== Cảm biến ======
#define DHTPIN 4
#define DHTTYPE DHT11
DHT dht(DHTPIN, DHTTYPE);

#define MQ135_PIN 34
#define LDR_PIN 35

// ====== LCD ======
LiquidCrystal_I2C lcd(0x27, 16, 2);

// ====== Cảnh báo ======
#define LED_PIN 2
#define BUZZER_PIN 15

// ====== Ngưỡng cảnh báo ======
int nguongNhietDo = 26;
int nguongDoAm   = 58;
int nguongMQ135  = 789;        // MQ135 ADC ngưỡng
int nguongAnhSangMin = 0;   // LDR map 0–1000
int nguongAnhSangMax = 1000;   // LDR map 0–1000

// ====== Biến chia sẻ ======
float nhietDo = 0;
float doAm = 0;
int mq135 = 0;
int anhSang = 0;

// Mutexx
SemaphoreHandle_t xMutex;

// ====== Kết nối WiFi ======
void setup_wifi() {
  delay(10);
  Serial.println("Đang kết nối WiFi...");
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nĐã kết nối WiFi thành công");
}

// ====== Callback MQTT (nhận lệnh từ ThingsBoard) ======
void callback(char* topic, byte* payload, unsigned int length) {
  payload[length] = '\0';  // thêm ký tự kết thúc chuỗi
  String data = String((char*)payload);
  Serial.print("Nhận RPC từ ThingsBoard: ");
  Serial.println(data);

  if (String(topic).startsWith("v1/devices/me/rpc/request/")) {
    if (data.indexOf("LED") >= 0) {
      if (data.indexOf("true") >= 0) {
        digitalWrite(LED_PIN, HIGH);
        Serial.println("RPC -> Bật đèn LED");
      } else {
        digitalWrite(LED_PIN, LOW);
        Serial.println("RPC -> Tắt đèn LED");
      }
    }
    if (data.indexOf("BUZZER") >= 0) {
      if (data.indexOf("true") >= 0) {
        digitalWrite(BUZZER_PIN, HIGH);
        Serial.println("RPC -> Bật còi BUZZER");
      } else {
        digitalWrite(BUZZER_PIN, LOW);
        Serial.println("RPC -> Tắt còi BUZZER");
      }
    }
  }
}

// ====== Kết nối MQTT ======
void reconnect() {
  while (!client.connected()) {
    Serial.print("Đang kết nối MQTT...");
    if (client.connect("ESP32_Client", token, NULL)) {
      Serial.println(" Thành công!");
      client.subscribe("v1/devices/me/rpc/request/+");  // đăng ký nhận RPC
    } else {
      Serial.print(" Lỗi, rc=");
      Serial.print(client.state());
      delay(2000);
    }
  }
}

// ====== Task đọc cảm biến ======
void TaskReadSensors(void *pvParameters) {
  int trang = 0;
  for (;;) {
    float t = dht.readTemperature();
    float h = dht.readHumidity();
    int mq_raw = analogRead(MQ135_PIN);     // MQ135 trực tiếp ADC
    int ldr_raw = analogRead(LDR_PIN);
    int ldr_map = map(ldr_raw, 0, 4095, 0, 1000); // ánh sáng map 0–1000

    if (xSemaphoreTake(xMutex, portMAX_DELAY) == pdTRUE) {
      nhietDo = t;
      doAm = h;
      mq135 = mq_raw;   // dùng ADC trực tiếp
      anhSang = ldr_map;
      xSemaphoreGive(xMutex);
    }

    // Hiển thị LCD
    lcd.clear();
    if (trang == 0) {
      lcd.setCursor(0, 0);
      lcd.print("Nhiet do: ");
      lcd.print(t, 1);
      lcd.print("C");
      lcd.setCursor(0, 1);
      lcd.print("Do am: ");
      lcd.print(h, 1);
      lcd.print("%");
    } else {
      lcd.setCursor(0, 0);
      lcd.print("MQ135: ");
      lcd.print(mq_raw);
      lcd.setCursor(0, 1);
      lcd.print("Anh sang: ");
      lcd.print(ldr_map);
    }
    trang = 1 - trang;
    vTaskDelay(2000 / portTICK_PERIOD_MS);
  }
}

// ====== Task gửi dữ liệu ======
void TaskSendData(void *pvParameters) {
  for (;;) {
    if (WiFi.status() != WL_CONNECTED) {
      setup_wifi();
    }

    if (!client.connected()) {
      reconnect();
    }
    client.loop();

    float t, h;
    int mq, ldr;

    if (xSemaphoreTake(xMutex, portMAX_DELAY) == pdTRUE) {
      t = nhietDo;
      h = doAm;
      mq = mq135;
      ldr = anhSang;
      xSemaphoreGive(xMutex);
    }

    // Serial monitor
    Serial.println("-----------------------------");
    Serial.print("Nhiệt độ (C) : "); Serial.println(t);
    Serial.print("Độ ẩm (%)    : "); Serial.println(h);
    Serial.print("MQ135        : "); Serial.println(mq);
    Serial.print("Ánh sáng     : "); Serial.println(ldr);

    // Kiểm tra cảnh báo
    bool canhbao = false;
    String cb = "";   // biến lưu nội dung cảnh báo chi tiết
    if (t > nguongNhietDo || h > nguongDoAm || mq > nguongMQ135 || ldr < nguongAnhSangMin || ldr > nguongAnhSangMax) {
      canhbao = true;
      Serial.println("⚠️  CẢNH BÁO: Giá trị vượt ngưỡng!");

      if (t > nguongNhietDo) {
        Serial.println("  -> Nhiệt độ vượt ngưỡng!");
        cb += "Nhiet do ";
      }
      if (h > nguongDoAm) {
        Serial.println("  -> Độ ẩm vượt ngưỡng!");
        cb += "Do am ";
      }
      if (mq > nguongMQ135) {
        Serial.println("  -> MQ135 vượt ngưỡng!");
        cb += "MQ135 ";
      }
      if (ldr < nguongAnhSangMin) {
        Serial.println("  -> Ánh sáng quá thấp!");
        cb += "Anh sang thap ";
      }
      if (ldr > nguongAnhSangMax) {
        Serial.println("  -> Ánh sáng quá cao!");
        cb += "Anh sang cao ";
      }

      lcd.clear();
      lcd.setCursor(0, 0);
      lcd.print("!! CANH BAO !!");
      lcd.setCursor(0, 1);
      lcd.print(cb.substring(0, 16));
    } else {
      Serial.println("✅ An toàn");
    }
    Serial.println("-----------------------------");

    // Gửi dữ liệu lên ThingsBoard
    String payload = "{";
    payload += "\"nhietdo\":"; payload += t; payload += ",";
    payload += "\"doam\":"; payload += h; payload += ",";
    payload += "\"mq135\":"; payload += mq; payload += ",";
    payload += "\"anhsang\":"; payload += ldr;
    if (canhbao) {
      payload += ",\"canhbao\":\"" + cb + "vuot nguong\"";
    } else {
      payload += ",\"canhbao\":\"An toan\"";
    }
    payload += "}";
    client.publish("v1/devices/me/telemetry", (char*) payload.c_str());
    Serial.print("Dữ liệu đã gửi -> ");
    Serial.println(payload);

    // Còi và đèn
    if (canhbao) {
      digitalWrite(LED_PIN, HIGH);
      digitalWrite(BUZZER_PIN, HIGH);
    } else {
      digitalWrite(LED_PIN, LOW);
      digitalWrite(BUZZER_PIN, LOW);
    }

    vTaskDelay(3000 / portTICK_PERIOD_MS);
  }
}

void setup() {
  Serial.begin(115200);
  setup_wifi();
  client.setServer(mqtt_server, mqtt_port);
  client.setCallback(callback);

  dht.begin();
  lcd.init();
  lcd.backlight();

  pinMode(LED_PIN, OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);

  xMutex = xSemaphoreCreateMutex();

  xTaskCreatePinnedToCore(TaskReadSensors, "TaskReadSensors", 4096, NULL, 1, NULL, 1);
  xTaskCreatePinnedToCore(TaskSendData, "TaskSendData", 4096, NULL, 2, NULL, 1);
}

void loop() {
  // FreeRTOS loop
}