#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <DHT.h>

// ====== Chân ======
#define DHTPIN 4
#define DHTTYPE DHT11
#define MQ135_PIN 34
#define LDR_PIN 35
#define BUZZER_PIN 18
#define LED_PIN 19

// ====== LCD ======
LiquidCrystal_I2C lcd(0x27, 16, 2);

// ====== DHT ======
DHT dht(DHTPIN, DHTTYPE);

// LCD 2 trang
int page = 0;
unsigned long lastSwitch = 0;
const unsigned long interval = 3000;

// MQ135
const int MQ135_AVG_COUNT = 10;
int MQ135_BASELINE = 0;         
int MQ135_THRESHOLD_OFFSET = 1500; 
int MQ135_THRESHOLD = 0;        
const int MQ135_HYST = 50;      
bool alertActive = false;

// Buzzer
unsigned long lastBeep = 0;
unsigned long beepOn = 200;
unsigned long beepOff = 300;
bool buzzerState = false;

// Biến hiển thị LCD
float lastTemp = 0;
float lastHum = 0;
int lastMQ = 0;
int lastLDR = 0;

// ===== Hàm đọc trung bình =====
int readMQ135Avg(int n = MQ135_AVG_COUNT){
  long sum=0;
  for(int i=0;i<n;i++){
    sum += analogRead(MQ135_PIN);
    delay(20);
  }
  return sum/n;
}

int readLDRAvg(int n = MQ135_AVG_COUNT){
  long sum=0;
  for(int i=0;i<n;i++){
    sum += analogRead(LDR_PIN);
    delay(10);
  }
  return sum/n;
}

float readTemperatureStable(int times=5){
  float sum=0; int valid=0;
  for(int i=0;i<times;i++){
    float temp = dht.readTemperature();
    if(!isnan(temp)){ sum+=temp; valid++; }
    delay(50);
  }
  if(valid==0) return NAN;
  return sum/valid;
}

float readHumidityStable(int times=5){
  float sum=0; int valid=0;
  for(int i=0;i<times;i++){
    float hum = dht.readHumidity();
    if(!isnan(hum)){ sum+=hum; valid++; }
    delay(50);
  }
  if(valid==0) return NAN;
  return sum/valid;
}

// ===== Setup =====
void setup(){
  Serial.begin(115200);
  lcd.init(); lcd.backlight();
  dht.begin();
  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(LED_PIN, OUTPUT);

  lcd.setCursor(0,0); lcd.print("ESP32 STARTING...");
  delay(1000);

  // ===== Đo baseline MQ135 =====
  lcd.clear(); lcd.setCursor(0,0); lcd.print("CALIB MQ135...");
  int maxMQ = 0;
  unsigned long startTime = millis();
  while(millis() - startTime < 5000){
    int mq = readMQ135Avg();
    if(mq>maxMQ) maxMQ = mq;
    lcd.setCursor(0,1); lcd.print("MQ135: "); lcd.print(mq); lcd.print("   ");
    delay(200);
  }
  MQ135_BASELINE = maxMQ;
  MQ135_THRESHOLD = MQ135_BASELINE + MQ135_THRESHOLD_OFFSET;
  lcd.clear();
  lcd.setCursor(0,0); lcd.print("BASELINE:"); lcd.print(MQ135_BASELINE);
  lcd.setCursor(0,1); lcd.print("THRESHOLD:"); lcd.print(MQ135_THRESHOLD);
  delay(2000);
  lcd.clear();
}

// ===== Loop =====
void loop(){
  float t = readTemperatureStable();
  float h = readHumidityStable();
  int mq135 = readMQ135Avg();
  int ldr = readLDRAvg();

  Serial.printf("T: %.1fC  H: %.1f%%  MQ:%d  L:%d\n", t, h, mq135, ldr);

  // Hysteresis MQ135
  if(!alertActive && mq135 > MQ135_THRESHOLD) alertActive = true;
  else if(alertActive && mq135 < (MQ135_THRESHOLD - MQ135_HYST)) alertActive = false;

  // Cảnh báo
  if(alertActive){
    digitalWrite(LED_PIN,HIGH);
    int diff = mq135 - MQ135_THRESHOLD;
    if(diff<50){ beepOn=200; beepOff=300; }
    else if(diff<150){ beepOn=150; beepOff=150; }
    else{ beepOn=100; beepOff=100; }

    unsigned long now = millis();
    if(buzzerState && now - lastBeep >= beepOn){
      buzzerState=false; digitalWrite(BUZZER_PIN,LOW); lastBeep=now;
    } else if(!buzzerState && now - lastBeep >= beepOff){
      buzzerState=true; digitalWrite(BUZZER_PIN,HIGH); lastBeep=now;
    }

    lcd.setCursor(0,0); lcd.print("!!! CANH BAO !!!   ");
    lcd.setCursor(0,1); lcd.print("MQ135: "); lcd.print(mq135); lcd.print("   ");
  } else {
    digitalWrite(BUZZER_PIN,LOW); digitalWrite(LED_PIN,LOW); buzzerState=false;

    // Hiển thị 2 trang LCD
    if(millis()-lastSwitch>interval){ page=!page; lastSwitch=millis(); }

    if(page==0){
      if(abs(t-lastTemp)>0.1 || abs(h-lastHum)>1){
        lcd.setCursor(0,0); lcd.print("Nhiet do: "); lcd.print(t,1); lcd.print("C   ");
        lcd.setCursor(0,1); lcd.print("Do am: "); lcd.print(h,0); lcd.print("%   ");
        lastTemp=t; lastHum=h;
      }
    } else {
      if(abs(mq135-lastMQ)>20 || abs(ldr-lastLDR)>20){
        lcd.setCursor(0,0); lcd.print("MQ135: "); lcd.print(mq135); lcd.print("   ");
        lcd.setCursor(0,1); lcd.print("Anh sang: "); lcd.print(ldr); lcd.print("   ");
        lastMQ=mq135; lastLDR=ldr;
      }
    }
  }

  delay(50);
}