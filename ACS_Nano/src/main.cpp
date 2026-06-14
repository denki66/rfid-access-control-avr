#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Keypad.h>
#include <SoftwareSerial.h>
#include "config.h"

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);
SoftwareSerial megaSerial(PIN_SW_RX, PIN_SW_TX);

const byte ROWS = 4;
const byte COLS = 3;
char keys[ROWS][COLS] = {
  {'1','2','3'},
  {'4','5','6'},
  {'7','8','9'},
  {'*','0','#'}
};
byte rowPins[ROWS] = {PIN_KP_R1, PIN_KP_R2, PIN_KP_R3, PIN_KP_R4};
byte colPins[COLS] = {PIN_KP_C1, PIN_KP_C2, PIN_KP_C3};
Keypad keypad = Keypad(makeKeymap(keys), rowPins, colPins, ROWS, COLS);

enum SystemState { WAITING_CARD, WAITING_SERVER, WAITING_PIN };
SystemState currentState = WAITING_CARD;

char currentUID[20] = {0};
char currentPIN[5] = {0};
uint8_t pinIndex = 0;

void updateScreen(const __FlashStringHelper* title, const __FlashStringHelper* data) {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(0, 20); display.println(title);
  display.setCursor(0, 40); display.println(data);
  display.display();
}

void updateScreen(const __FlashStringHelper* title, const char* data) {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(0, 20); display.println(title);
  display.setCursor(0, 40); display.println(data);
  display.display();
}

void showErrorAndReset(const __FlashStringHelper* errorMsg) {
  updateScreen(F("--- ERROR ---"), errorMsg);
  delay(2500);
  currentState = WAITING_CARD;
  updateScreen(F("SCAN CARD"), F("Waiting..."));
}

void setup() {
  Serial.begin(9600);
  megaSerial.begin(9600);
  Wire.begin();
  if(!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) display.begin(SSD1306_SWITCHCAPVCC, 0x3D);
  
  updateScreen(F("SCAN CARD"), F("Waiting..."));
}

void loop() {
  // СЛУШАЕМ СЕРВЕР
  if (megaSerial.available() > 0) {
    char resp[15];
    size_t len = megaSerial.readBytesUntil('\n', resp, sizeof(resp)-1);
    resp[len] = '\0';
    for(int i=len-1; i>=0; i--) if(resp[i]=='\r'||resp[i]==' ') resp[i]='\0';

    if (currentState == WAITING_SERVER) {
      if (strcmp(resp, "OK") == 0) {
        pinIndex = 0; currentPIN[0] = '\0';
        updateScreen(F("CARD OK"), F("Enter PIN:"));
        currentState = WAITING_PIN;
      } 
      else if (strcmp(resp, "OPEN") == 0) {
        updateScreen(F("ACCESS GRANTED"), F("Door Open"));
        delay(3000); 
        currentState = WAITING_CARD;
        updateScreen(F("SCAN CARD"), F("Waiting..."));
      }
      else if (strcmp(resp, "E_UNK") == 0) showErrorAndReset(F("Unknown Card"));
      else if (strcmp(resp, "E_BLK") == 0) showErrorAndReset(F("User Blocked"));
      else if (strcmp(resp, "E_IN") == 0) showErrorAndReset(F("Already Inside"));
      else if (strcmp(resp, "E_OUT") == 0) showErrorAndReset(F("Already Outside"));
      else if (strcmp(resp, "E_PIN") == 0) showErrorAndReset(F("Wrong PIN"));
    }
  }

  // ЧТЕНИЕ КАРТЫ
  if (currentState == WAITING_CARD && Serial.available() > 0) {
    size_t len = Serial.readBytesUntil('\n', currentUID, sizeof(currentUID)-1);
    currentUID[len] = '\0';
    for(int i=len-1; i>=0; i--) if(currentUID[i]=='\r'||currentUID[i]==' ') currentUID[i]='\0';
    
    if (strlen(currentUID) > 0) {
      megaSerial.print(F("1:")); 
      megaSerial.println(currentUID);
      currentState = WAITING_SERVER;
      updateScreen(F("VERIFYING..."), F("Please wait"));
    }
  }

  // ВВОД ПИН-КОДА
  char key = keypad.getKey();
  if (currentState == WAITING_PIN && key) {
    if (key == '*') {
      showErrorAndReset(F("Cancelled"));
    } else if (key != '#' && pinIndex < 4) {
      currentPIN[pinIndex++] = key; currentPIN[pinIndex] = '\0';
      
      char stars[5] = {0};
      for(uint8_t i=0; i<pinIndex; i++) stars[i] = '*';
      updateScreen(F("ENTER PIN:"), stars);

      if (pinIndex == 4) {
        megaSerial.print(F("2:"));
        megaSerial.print(currentUID);
        megaSerial.print(F(":"));
        megaSerial.println(currentPIN);
        
        currentState = WAITING_SERVER;
        updateScreen(F("VERIFYING PIN..."), F("Please wait"));
      }
    }
  }
}