#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

// OLED Display (I2C: SDA=PB7, SCL=PB6)
Adafruit_SSD1306 display(128, 64, &Wire, -1);

// Pin Definitions (Aapke final Zero PCB connections ke hisaab se)
#define TX_PIN     PA8   // 1k -> 2N2222 Base
#define RX_PIN     PA0   // LM358 Pin 7 -> 1N4148 -> 10k/10k divider -> PA0
#define POT_PIN    PA1   // Sensitivity Potentiometer (Middle pin)
#define BTN_PIN    PA4   // Push Button (Zero / Mode)
#define IRON_PIN   PA5   // Iron ON/OFF Switch
#define BUZZ_PIN   PB0   // Passive Piezo Buzzer
#define LED_GRN    PB1   // Green LED (Gold / Silver / Coin)
#define LED_RED    PB2   // Red LED (Iron / Loha)

// Variables
int baseVal = 0;
int sens = 2;
int mode = 0;          // 0=ALL, 1=JEWEL (No Iron), 2=COIN+
bool feOn = true;
bool oledOk = false;
uint8_t wave[60];

void beep(int freq, int durationMs) {
  tone(BUZZ_PIN, freq, durationMs);
  delay(durationMs + 10);
  noTone(BUZZ_PIN);
}

int readRX() {
  long sum = 0;
  for (int i = 0; i < 64; i++) {
    sum += analogRead(RX_PIN);
  }
  return (int)(sum / 64);
}

void doGroundBalance() {
  delay(30);
  baseVal = readRX();
}

void setup() {
  // I2C Pins STM32F401 Blackpill ke liye
  Wire.setSDA(PB7);
  Wire.setSCL(PB6);
  Wire.begin();

  // Pin Modes
  pinMode(TX_PIN, OUTPUT);
  pinMode(RX_PIN, INPUT_ANALOG);
  pinMode(POT_PIN, INPUT_ANALOG);
  pinMode(BTN_PIN, INPUT_PULLUP);
  pinMode(IRON_PIN, INPUT_PULLUP);
  pinMode(BUZZ_PIN, OUTPUT);
  pinMode(LED_GRN, OUTPUT);
  pinMode(LED_RED, OUTPUT);

  analogReadResolution(12); // STM32 12-bit ADC (0 - 4095)

  for (int i = 0; i < 60; i++) wave[i] = 0;

  // OLED Init
  if (display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    oledOk = true;
  } else if (display.begin(SSD1306_SWITCHCAPVCC, 0x3D)) {
    oledOk = true;
  }

  // TX Coil 15.6 kHz Square Wave shuru karein
  analogWriteFrequency(15625);
  analogWrite(TX_PIN, 128); // 50% duty cycle

  delay(300);
  doGroundBalance();

  // Startup Beep
  beep(1200, 80);
  beep(1600, 100);
}

void loop() {
  // Controls padhein
  int potRaw = analogRead(POT_PIN);
  sens = map(potRaw, 0, 4095, 1, 5);
  feOn = (digitalRead(IRON_PIN) == LOW);

  // Push Button (PA4): Short press = Zero/GB, Long press = Mode Change
  if (digitalRead(BTN_PIN) == LOW) {
    unsigned long t0 = millis();
    while (digitalRead(BTN_PIN) == LOW) {
      delay(10);
    }
    if (millis() - t0 >= 600) {
      mode = (mode + 1) % 3;
      for (int m = 0; m <= mode; m++) {
        beep(1400, 60);
        delay(40);
      }
    } else {
      doGroundBalance();
      beep(1800, 90);
    }
  }

  // RX Signal read karein
  int curRX = readRX();
  int diff = curRX - baseVal;

  // Sensitivity threshold (12-bit ADC ke hisaab se)
  int thresh = (6 - sens) * 25; // S:5 par sabse sensitive, S:1 par kam
  bool hit = (diff > thresh);

  // Basic Ferrous vs Non-Ferrous estimation (signal jump ke hisaab se)
  // Asli phase ID ke liye aap baad mein RX/TX zero-crossing add kar sakte hain
  int tid = 0;
  bool isIron = false;
  if (hit) {
    tid = constrain(map(diff, thresh, thresh + 600, 15, 95), 1, 99);
    isIron = (tid < 30);
  }

  bool showHit = hit;
  if (hit) {
    if (!feOn && isIron) showHit = false;
    if (mode == 1 && isIron) showHit = false;
    if (mode == 2 && tid < 50) showHit = false;
  }

  // Waveform buffer update
  for (int i = 0; i < 59; i++) {
    wave[i] = wave[i + 1];
  }
  wave[59] = showHit ? constrain(map(diff, 0, 800, 1, 10), 1, 10) : 0;

  // Audio & LED Output
  if (showHit) {
    if (isIron) {
      digitalWrite(LED_RED, HIGH);
      digitalWrite(LED_GRN, LOW);
      beep(500, 45); // Low tone for Iron
    } else {
      digitalWrite(LED_GRN, HIGH);
      digitalWrite(LED_RED, LOW);
      int f = constrain(map(diff, thresh, thresh + 600, 1200, 2400), 1200, 2400);
      beep(f, 55); // High tone for Gold/Silver/Coin
    }
  } else {
    digitalWrite(LED_GRN, LOW);
    digitalWrite(LED_RED, LOW);
    noTone(BUZZ_PIN);
  }

  // OLED Update
  if (oledOk) {
    display.clearDisplay();
    display.setTextColor(1);
    display.setTextSize(1);

    display.setCursor(0, 0);
    display.print("STM32 VLF");
    display.setCursor(62, 0);
    display.print("RX:");
    display.print(curRX);

    display.setCursor(0, 11);
    display.print("SIG:+");
    display.print(max(0, diff));
    display.setCursor(52, 11);
    display.print("S:");
    display.print(sens);
    display.setCursor(76, 11);
    display.print(feOn ? "FE:ON" : "FE:OF");

    display.setCursor(0, 22);
    if (showHit) {
      display.print("TID:");
      if (tid < 10) display.print('0');
      display.print(tid);
      display.setCursor(48, 22);
      if (isIron) display.print("[IRON/LOHA]");
      else if (tid <= 55) display.print("[GOLD/RING]");
      else display.print("[COIN/SILV]");
    } else {
      display.print("MODE:");
      if (mode == 0) display.print("ALL   ");
      else if (mode == 1) display.print("JEWEL ");
      else display.print("COIN+ ");
      display.print("READY");
    }

    display.drawRect(0, 36, 128, 26, 1);
    for (int x = 0; x < 59; x++) {
      display.drawLine((x * 2) + 4, 59 - wave[x] * 2, ((x + 1) * 2) + 4, 59 - wave[x + 1] * 2, 1);
    }
    display.display();
  }
}
