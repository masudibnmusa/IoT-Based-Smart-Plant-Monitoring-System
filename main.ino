// ============================================================
//   Smart Plant Monitoring System - Arduino UNO
//   FIXED: RAM optimized, OLED working, Motion SMS Alert
//   NEW: Manual OLED screen switch button added
//   NEW: Mode change button added (AUTO <-> MANUAL)
// ============================================================

#include <DHT.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <SoftwareSerial.h>

// ============================================================
//                     PIN DEFINITIONS
// ============================================================
#define DHT_PIN        7
#define PIR_PIN        8
#define RELAY_PIN      6
#define BUZZER_PIN     9
#define PUMP_BTN_PIN   2    // Pump toggle button
#define SCREEN_BTN_PIN 3    // Screen switch button
#define MODE_BTN_PIN   4    // NEW: Mode change button (AUTO <-> MANUAL)
#define SOIL_PIN       A0
#define SIM_TX_PIN     10
#define SIM_RX_PIN     11

// ============================================================
//                     OLED CONFIGURATION
// ============================================================
#define SCREEN_WIDTH  128
#define SCREEN_HEIGHT 64
#define OLED_RESET    -1
#define OLED_ADDRESS  0x3C

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

// ============================================================
//                     CONFIGURATION
// ============================================================
#define DHTTYPE DHT11

const int DRY_VALUE          = 850;
const int WET_VALUE          = 300;
const int MOISTURE_THRESHOLD = 30;

const char PHONE_NUMBER[] PROGMEM = "+8801892129102";

// SMS repeat while motion active
const unsigned long SMS_REPEAT_INTERVAL = 30000UL;

const unsigned long SENSOR_INTERVAL  = 2000UL;
const unsigned long BUZZER_DURATION  = 1000UL;
const unsigned long DEBOUNCE_DELAY   = 300UL;

// ============================================================
//                     OBJECTS
// ============================================================
DHT dht(DHT_PIN, DHTTYPE);
SoftwareSerial sim800l(SIM_RX_PIN, SIM_TX_PIN);

// ============================================================
//                     GLOBAL VARIABLES
// ============================================================
float temperature         = 0.0;
float humidity            = 0.0;
int   soilMoisturePercent = 0;
bool  motionDetected      = false;
bool  autoMode            = true;
bool  pumpState           = false;
bool  buzzerActive        = false;
bool  oledOK              = false;

// Screen: 0=Temp&Hum, 1=Soil&Pump, 2=Motion&Status
int   oledScreen          = 0;
const int TOTAL_SCREENS   = 3;

unsigned long lastSensorRead     = 0;
unsigned long lastDebounce       = 0;   // Pump button debounce
unsigned long lastScreenDebounce = 0;   // Screen button debounce
unsigned long lastModeDebounce   = 0;   // NEW: Mode button debounce
unsigned long buzzerStartTime    = 0;
unsigned long lastMotionSMSTime  = 0;

bool previousPIRState            = false;
bool lastModeBtnState            = HIGH; // NEW: for edge detection

// Phone number buffer
char phoneBuffer[16];

// ============================================================
//                          SETUP
// ============================================================
void setup() {
  Serial.begin(9600);
  Serial.println(F("=== Starting ==="));

  // Read phone from PROGMEM
  strcpy_P(phoneBuffer, PHONE_NUMBER);

  // Pins
  pinMode(RELAY_PIN,      OUTPUT);
  pinMode(BUZZER_PIN,     OUTPUT);
  pinMode(PIR_PIN,        INPUT);
  pinMode(PUMP_BTN_PIN,   INPUT_PULLUP);
  pinMode(SCREEN_BTN_PIN, INPUT_PULLUP);
  pinMode(MODE_BTN_PIN,   INPUT_PULLUP); // NEW mode button

  digitalWrite(RELAY_PIN,  LOW);
  digitalWrite(BUZZER_PIN, LOW);

  // DHT
  dht.begin();

  // OLED
  Wire.begin();
  if (display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDRESS)) {
    oledOK = true;
    Serial.println(F("OLED OK"));
    showStartupScreen();
  } else {
    Serial.println(F("OLED FAILED - Check wiring!"));
    Serial.println(F("SDA->A4  SCL->A5"));
    oledOK = false;
  }

  // SIM800L
  if (oledOK) {
    display.clearDisplay();
    display.setTextSize(1);
    display.setTextColor(SSD1306_WHITE);
    display.setCursor(0, 20);
    display.println(F("  SIM800L Init..."));
    display.display();
  }

  sim800l.begin(9600);
  delay(5000);
  initSIM800L();

  // Ready
  if (oledOK) {
    display.clearDisplay();
    display.setTextSize(1);
    display.setTextColor(SSD1306_WHITE);
    display.setCursor(20, 15);
    display.println(F("System Ready!"));
    display.setCursor(15, 35);
    display.println(F("Monitoring ON"));
    display.display();
    delay(2000);
  }

  // Draw first screen
  if (oledOK) updateOLED();

  Serial.print(F("Free RAM: "));
  Serial.println(freeRam());
  Serial.println(F("=== Ready ==="));
}

// ============================================================
//                     STARTUP SCREEN
// ============================================================
void showStartupScreen() {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);

  // Border
  display.drawRect(0, 0, 128, 64, SSD1306_WHITE);

  display.setTextSize(1);
  display.setCursor(20, 8);
  display.println(F("Smart Plant"));

  display.setTextSize(2);
  display.setCursor(10, 22);
  display.println(F("Monitor"));

  display.setTextSize(1);
  display.setCursor(40, 45);
  display.println(F(""));

  display.display();
  delay(2500);
}

// ============================================================
//              FREE RAM CHECK
// ============================================================
int freeRam() {
  extern int __heap_start, *__brkval;
  int v;
  return (int)&v - (__brkval == 0 ?
         (int)&__heap_start : (int)__brkval);
}

// ============================================================
//              SIM800L INITIALIZATION
// ============================================================
void initSIM800L() {
  bool simOK = false;

  for (int i = 0; i < 5; i++) {
    sim800l.println(F("AT"));
    delay(1000);
    if (readSIMCheck()) {
      simOK = true;
      Serial.println(F("SIM800L OK"));
      break;
    }
    Serial.print(F("Retry: "));
    Serial.println(i + 1);
    delay(1000);
  }

  if (!simOK) {
    Serial.println(F("SIM800L not responding!"));
    if (oledOK) {
      display.clearDisplay();
      display.setCursor(0, 20);
      display.println(F("SIM800L Error!"));
      display.setCursor(0, 35);
      display.println(F("Check wiring!"));
      display.display();
      delay(3000);
    }
  }

  sim800l.println(F("ATE0"));
  delay(500);
  flushSIM();

  sim800l.println(F("AT+CMGF=1"));
  delay(500);
  flushSIM();

  sim800l.println(F("AT+CSCS=\"GSM\""));
  delay(500);
  flushSIM();

  sim800l.println(F("AT+CMGDA=\"DEL ALL\""));
  delay(2000);
  flushSIM();

  Serial.println(F("SIM800L Ready"));
}

// Check if SIM responded OK
bool readSIMCheck() {
  unsigned long start = millis();
  while (millis() - start < 1000) {
    if (sim800l.available()) {
      char c = sim800l.read();
      if (c == 'O') {
        delay(10);
        if (sim800l.available()) {
          c = sim800l.read();
          if (c == 'K') {
            flushSIM();
            return true;
          }
        }
      }
    }
  }
  return false;
}

// Flush SIM800L buffer
void flushSIM() {
  delay(100);
  while (sim800l.available()) {
    sim800l.read();
  }
}

// ============================================================
//                        MAIN LOOP
// ============================================================
void loop() {
  unsigned long now = millis();

  // 1. Pump button
  handlePumpButton(now);

  // 2. Screen switch button
  handleScreenButton(now);

  // 3. NEW: Mode change button
  handleModeButton(now);

  // 4. Sensors
  if (now - lastSensorRead >= SENSOR_INTERVAL) {
    lastSensorRead = now;
    readSensors();
    if (autoMode) {
      handleAutoMode();
    }
    // Refresh current screen with new data
    if (oledOK) updateOLED();
  }

  // 5. PIR
  handlePIR(now);

  // 6. Buzzer timer
  if (buzzerActive) {
    if (now - buzzerStartTime >= BUZZER_DURATION) {
      digitalWrite(BUZZER_PIN, LOW);
      buzzerActive = false;
    }
  }
}

// ============================================================
//         MODE CHANGE BUTTON HANDLER  <-- NEW
// ============================================================
void handleModeButton(unsigned long now) {
  bool currentState = digitalRead(MODE_BTN_PIN);

  // Edge detection: only trigger on press (HIGH -> LOW)
  if (lastModeBtnState == HIGH && currentState == LOW) {
    if (now - lastModeDebounce >= DEBOUNCE_DELAY) {
      lastModeDebounce = now;

      // Toggle AUTO <-> MANUAL
      autoMode = !autoMode;

      // If switching back to AUTO, turn pump off
      // and let auto logic decide on next sensor read
      if (autoMode) {
        pumpState = false;
        digitalWrite(RELAY_PIN, LOW);
        Serial.println(F("Mode: AUTO"));
      } else {
        Serial.println(F("Mode: MANUAL"));
      }

      // Three quick beeps = mode changed
      modeSwitchBeep();

      if (oledOK) updateOLED();
    }
  }

  lastModeBtnState = currentState;
}

// ============================================================
//         SCREEN SWITCH BUTTON HANDLER
// ============================================================
void handleScreenButton(unsigned long now) {
  // Button pressed (LOW because INPUT_PULLUP)
  if (digitalRead(SCREEN_BTN_PIN) == LOW) {
    if (now - lastScreenDebounce >= DEBOUNCE_DELAY) {
      lastScreenDebounce = now;

      // Go to next screen
      oledScreen = (oledScreen + 1) % TOTAL_SCREENS;

      Serial.print(F("Screen switched to: "));
      Serial.println(oledScreen);

      // Update display immediately
      if (oledOK) updateOLED();

      // Short double beep as feedback
      screenSwitchBeep();
    }
  }
}

// ============================================================
//         PUMP BUTTON HANDLER
// ============================================================
void handlePumpButton(unsigned long now) {
  if (digitalRead(PUMP_BTN_PIN) == LOW) {
    if (now - lastDebounce >= DEBOUNCE_DELAY) {
      lastDebounce = now;
      autoMode     = false;
      pumpState    = !pumpState;
      digitalWrite(RELAY_PIN, pumpState ? HIGH : LOW);

      Serial.print(F("Pump Button: "));
      Serial.println(pumpState ? F("ON") : F("OFF"));

      startBuzzer();
      if (oledOK) updateOLED();
    }
  }
}

// ============================================================
//                     SENSOR READING
// ============================================================
void readSensors() {
  float t = dht.readTemperature();
  float h = dht.readHumidity();

  if (!isnan(t)) temperature = t;
  else Serial.println(F("DHT Temp err"));

  if (!isnan(h)) humidity = h;
  else Serial.println(F("DHT Hum err"));

  int raw = analogRead(SOIL_PIN);
  soilMoisturePercent = map(raw, DRY_VALUE, WET_VALUE, 0, 100);
  soilMoisturePercent = constrain(soilMoisturePercent, 0, 100);

  Serial.print(F("T:")); Serial.print((int)temperature);
  Serial.print(F("C H:")); Serial.print((int)humidity);
  Serial.print(F("% S:")); Serial.print(soilMoisturePercent);
  Serial.print(F("% P:")); Serial.print(pumpState ? "ON" : "OFF");
  Serial.print(F(" M:")); Serial.println(autoMode ? "AUTO" : "MAN");
}

// ============================================================
//                   AUTO WATERING
// ============================================================
void handleAutoMode() {
  if (soilMoisturePercent < MOISTURE_THRESHOLD) {
    if (!pumpState) {
      Serial.println(F("AUTO: Pump ON"));
      startBuzzer();
    }
    pumpState = true;
  } else {
    if (pumpState) {
      Serial.println(F("AUTO: Pump OFF"));
    }
    pumpState = false;
  }
  digitalWrite(RELAY_PIN, pumpState ? HIGH : LOW);
}

// ============================================================
//                   PIR MOTION HANDLER
// ============================================================
void handlePIR(unsigned long now) {
  bool currentPIR = (digitalRead(PIR_PIN) == HIGH);

  // New motion (LOW -> HIGH)
  if (currentPIR && !previousPIRState) {
    motionDetected = true;
    Serial.println(F("MOTION DETECTED!"));
    startBuzzer();
    sendMotionSMS();
    lastMotionSMSTime = now;

    // Force show motion screen
    oledScreen = 2;
    if (oledOK) updateOLED();
  }

  // Motion still active - repeat SMS
  else if (currentPIR && previousPIRState) {
    if (now - lastMotionSMSTime >= SMS_REPEAT_INTERVAL) {
      Serial.println(F("Repeat motion SMS"));
      sendMotionSMS();
      lastMotionSMSTime = now;
    }
  }

  // Motion stopped (HIGH -> LOW)
  else if (!currentPIR && previousPIRState) {
    motionDetected = false;
    Serial.println(F("Motion cleared"));
    if (oledOK) updateOLED();
  }

  previousPIRState = currentPIR;
}

// ============================================================
//                     BUZZER HELPERS
// ============================================================
void startBuzzer() {
  digitalWrite(BUZZER_PIN, HIGH);
  buzzerStartTime = millis();
  buzzerActive    = true;
}

// Double beep for screen switch feedback
void screenSwitchBeep() {
  digitalWrite(BUZZER_PIN, HIGH);
  delay(60);
  digitalWrite(BUZZER_PIN, LOW);
  delay(60);
  digitalWrite(BUZZER_PIN, HIGH);
  delay(60);
  digitalWrite(BUZZER_PIN, LOW);
}

// NEW: Triple beep for mode switch feedback
void modeSwitchBeep() {
  digitalWrite(BUZZER_PIN, HIGH);
  delay(60);
  digitalWrite(BUZZER_PIN, LOW);
  delay(60);
  digitalWrite(BUZZER_PIN, HIGH);
  delay(60);
  digitalWrite(BUZZER_PIN, LOW);
  delay(60);
  digitalWrite(BUZZER_PIN, HIGH);
  delay(60);
  digitalWrite(BUZZER_PIN, LOW);
}

// ============================================================
//                     OLED DISPLAY
// ============================================================
void updateOLED() {
  if (!oledOK) return;
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);

  switch (oledScreen) {
    case 0: drawScreen0(); break;
    case 1: drawScreen1(); break;
    case 2: drawScreen2(); break;
  }

  display.display();
}

// ============================================================
//          SCREEN INDICATOR (shows which screen active)
// ============================================================
void drawScreenIndicator() {
  for (int i = 0; i < TOTAL_SCREENS; i++) {
    int x = 104 + (i * 9);
    if (i == oledScreen) {
      display.fillCircle(x, 4, 3, SSD1306_WHITE);
    } else {
      display.drawCircle(x, 4, 3, SSD1306_WHITE);
    }
  }
}

// ============================================================
//       SCREEN 0: Temperature & Humidity
// ============================================================
void drawScreen0() {
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.print(F("Temp & Humidity"));
  drawScreenIndicator();
  display.drawLine(0, 10, 127, 10, SSD1306_WHITE);

  display.setTextSize(1);
  display.setCursor(5, 15);
  display.print(F("TEMP"));

  display.setTextSize(2);
  display.setCursor(0, 26);
  display.print((int)temperature);
  display.print((char)247);
  display.print(F("C"));

  display.drawLine(64, 11, 64, 52, SSD1306_WHITE);

  display.setTextSize(1);
  display.setCursor(72, 15);
  display.print(F("HUM"));

  display.setTextSize(2);
  display.setCursor(68, 26);
  display.print((int)humidity);
  display.print(F("%"));

  drawBottomBar();
}

// ============================================================
//       SCREEN 1: Soil Moisture & Pump
// ============================================================
void drawScreen1() {
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.print(F("Soil & Pump"));
  drawScreenIndicator();
  display.drawLine(0, 10, 127, 10, SSD1306_WHITE);

  display.setTextSize(1);
  display.setCursor(0, 13);
  display.print(F("Soil Moisture:"));

  display.setTextSize(2);
  display.setCursor(0, 24);
  display.print(soilMoisturePercent);
  display.print(F("%"));

  display.setTextSize(1);
  display.setCursor(65, 27);
  if (soilMoisturePercent < MOISTURE_THRESHOLD) {
    display.fillRoundRect(62, 23, 40, 14, 2, SSD1306_WHITE);
    display.setTextColor(SSD1306_BLACK);
    display.setCursor(67, 27);
    display.print(F("DRY!"));
    display.setTextColor(SSD1306_WHITE);
  } else {
    display.drawRoundRect(62, 23, 40, 14, 2, SSD1306_WHITE);
    display.setCursor(67, 27);
    display.print(F("WET"));
  }

  display.drawRect(0, 42, 128, 9, SSD1306_WHITE);
  int fill = map(soilMoisturePercent, 0, 100, 0, 126);
  display.fillRect(1, 43, fill, 7, SSD1306_WHITE);

  drawBottomBar();
}

// ============================================================
//       SCREEN 2: Motion & System Status
// ============================================================
void drawScreen2() {
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.print(F("System Status"));
  drawScreenIndicator();
  display.drawLine(0, 10, 127, 10, SSD1306_WHITE);

  if (motionDetected) {
    display.fillRoundRect(2, 13, 124, 18, 3, SSD1306_WHITE);
    display.setTextColor(SSD1306_BLACK);
    display.setTextSize(1);
    display.setCursor(8, 19);
    display.print(F("!! MOTION DETECTED !!"));
    display.setTextColor(SSD1306_WHITE);
  } else {
    display.drawRoundRect(2, 13, 124, 18, 3, SSD1306_WHITE);
    display.setTextSize(1);
    display.setCursor(28, 19);
    display.print(F("No Motion"));
  }

  display.setTextSize(1);

  display.setCursor(0, 37);
  display.print(F("T:"));
  display.print((int)temperature);
  display.print(F("C"));

  display.setCursor(48, 37);
  display.print(F("H:"));
  display.print((int)humidity);
  display.print(F("%"));

  display.setCursor(88, 37);
  display.print(F("S:"));
  display.print(soilMoisturePercent);
  display.print(F("%"));

  drawBottomBar();
}

// ============================================================
//       SHARED BOTTOM STATUS BAR
// ============================================================
void drawBottomBar() {
  display.drawLine(0, 53, 127, 53, SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(0, 56);

  if (autoMode) {
    display.print(F("AUTO"));
  } else {
    display.print(F("MAN "));
  }

  display.print(F(" Pump:"));
  display.print(pumpState ? F("ON ") : F("OFF"));

  display.print(F(" M:"));
  display.print(motionDetected ? F("YES") : F("NO "));
}

// ============================================================
//                   SEND MOTION SMS
// ============================================================
void sendMotionSMS() {
  Serial.println(F("Sending SMS..."));

  sim800l.println(F("AT+CMGF=1"));
  delay(500);
  flushSIM();

  sim800l.print(F("AT+CMGS=\""));
  sim800l.print(phoneBuffer);
  sim800l.println(F("\""));
  delay(500);
  flushSIM();

  sim800l.print(F("ALERT: Motion detected!\n"));
  sim800l.print(F("Temp: "));
  sim800l.print((int)temperature);
  sim800l.print(F("C\n"));
  sim800l.print(F("Hum: "));
  sim800l.print((int)humidity);
  sim800l.print(F("%\n"));
  sim800l.print(F("Soil: "));
  sim800l.print(soilMoisturePercent);
  sim800l.print(F("% "));
  sim800l.print(soilMoisturePercent < MOISTURE_THRESHOLD ?
                F("DRY") : F("WET"));
  sim800l.print(F("\nPump: "));
  sim800l.print(pumpState ? F("ON") : F("OFF"));

  delay(200);
  sim800l.write(26); // Ctrl+Z
  delay(6000);
  flushSIM();

  Serial.println(F("SMS Sent!"));
}
