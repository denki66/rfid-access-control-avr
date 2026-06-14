#include <Arduino.h>
#include <Servo.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Keypad.h>
#include <EEPROM.h>
#include "config.h"

Servo doorLock;
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);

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

struct UserRecord {
  char uid[6];           
  unsigned long pinHash; 
  bool isInside;         
  bool isBlocked;        
};

const int MAX_USERS = 40; 
const int EEPROM_MAGIC_BYTE_ADDR = 0; 
const int EEPROM_START_ADDR = 1;      

enum ServerState { 
  MODE_NORMAL, 
  MODE_AUTH, 
  MODE_ADMIN_MENU, 
  MODE_ADD_USER_CARD, 
  MODE_ADD_USER_PIN, 
  MODE_ADD_USER_PIN_CONFIRM,
  MODE_BROWSE_USERS,
  MODE_SCAN_EDIT_WAIT,       
  MODE_SCAN_EDIT_ACTION,
  MODE_CONFIRM_DELETE 
};

ServerState currentState = MODE_NORMAL;

char adminPinBuffer[5] = {0};
char firstPinBuffer[5] = {0}; 
uint8_t adminPinIndex = 0;

char newUserUid[6] = {0}; 
int browseIndex = -1; 
int editTargetIndex = -1;
int deleteTargetIndex = -1; 

unsigned long hashPIN(const char* str) {
    unsigned long hash = 5381;
    int c;
    while ((c = *str++)) {
        hash = ((hash << 5) + hash) + c; 
    }
    return hash;
}

void initEEPROM() {
  if (EEPROM.read(EEPROM_MAGIC_BYTE_ADDR) != 'W') {
    for(int i = 0; i < MAX_USERS; i++) {
      UserRecord emptyUser = {"", 0, false, false};
      EEPROM.put(EEPROM_START_ADDR + (i * sizeof(UserRecord)), emptyUser);
    }
    UserRecord masterAdmin;
    strcpy(masterAdmin.uid, "A1B2");
    masterAdmin.pinHash = hashPIN("1234"); 
    masterAdmin.isInside = false;
    masterAdmin.isBlocked = false;
    EEPROM.put(EEPROM_START_ADDR, masterAdmin);
    EEPROM.write(EEPROM_MAGIC_BYTE_ADDR, 'W');
  }
}

void logToScreen(const __FlashStringHelper* status, const char* details) {
  display.clearDisplay(); display.setTextColor(SSD1306_WHITE); display.setTextSize(1);
  display.setCursor(0, 5);  display.println(F("--- SERVER CORE ---"));
  display.setCursor(0, 25); display.println(status);
  display.setCursor(0, 45); display.println(details); display.display();
}

void logToScreen(const __FlashStringHelper* status, const __FlashStringHelper* details) {
  display.clearDisplay(); display.setTextColor(SSD1306_WHITE); display.setTextSize(1);
  display.setCursor(0, 5);  display.println(F("--- SERVER CORE ---"));
  display.setCursor(0, 25); display.println(status);
  display.setCursor(0, 45); display.println(details); display.display();
}

void serverLog(const __FlashStringHelper* status, const char* details) {
  if (currentState == MODE_NORMAL) logToScreen(status, details);
}
void serverLog(const __FlashStringHelper* status, const __FlashStringHelper* details) {
  if (currentState == MODE_NORMAL) logToScreen(status, details);
}


void drawAdminMenu() {
  display.clearDisplay(); display.setTextColor(SSD1306_WHITE); display.setTextSize(1);
  display.setCursor(0, 0);  display.println(F("-- ADMIN MENU --"));
  display.setCursor(0, 15); display.println(F("1: Add User"));
  display.setCursor(0, 25); display.println(F("2: Browse DB")); 
  display.setCursor(0, 35); display.println(F("3: Scan & Edit")); 
  display.setCursor(0, 50); display.println(F("#: Exit")); display.display();
}

void drawUserCard(int index, const UserRecord& user) {
  display.clearDisplay(); display.setTextColor(SSD1306_WHITE); display.setTextSize(1);
  display.setCursor(0, 0); display.print(F("UID: ")); display.print(user.uid); display.print(F(" (")); display.print(index); display.println(F(")"));
  display.setCursor(0, 15); display.print(F("Loc:"));
  if (user.isInside) display.print(F("[IN] ")); else display.print(F("[OUT] "));
  if (user.isBlocked) display.print(F("St:[BLK]")); else display.print(F("St:[OK]"));
  display.setCursor(0, 30); display.println(F("4<-Prev   Next->6"));
  display.setCursor(0, 45); display.println(F("2:Del 3:Blk/Unblk"));
  display.setCursor(0, 55); display.println(F("#:Exit Menu")); display.display();
}

void drawScanEditMenu(const UserRecord& user) {
  display.clearDisplay(); display.setTextColor(SSD1306_WHITE); display.setTextSize(1);
  display.setCursor(0, 0); display.print(F("EDIT: ")); display.println(user.uid);
  display.setCursor(0, 15); display.print(F("St: "));
  if(user.isInside) display.print(F("[IN] ")); else display.print(F("[OUT] "));
  if(user.isBlocked) display.println(F("[BLK]")); else display.println(F("[OK]"));
  display.setCursor(0, 35); display.println(F("1: Delete User"));
  display.setCursor(0, 45); display.println(F("2: Toggle Block"));
  display.setCursor(0, 55); display.println(F("#: Cancel")); display.display();
}

void drawConfirmDeleteMenu() {
  display.clearDisplay(); display.setTextColor(SSD1306_WHITE); display.setTextSize(1);
  display.setCursor(0, 10); display.println(F("WARNING!"));
  display.setCursor(0, 25); display.println(F("Delete user?"));
  display.setCursor(0, 45); display.println(F("1: YES (Confirm)"));
  display.setCursor(0, 55); display.println(F("#: NO (Cancel)")); display.display();
}

int findNextUser(int startIndex, int direction) {
  int i = startIndex + direction;
  while (i >= 1 && i < MAX_USERS) { 
    UserRecord temp; EEPROM.get(EEPROM_START_ADDR + (i * sizeof(UserRecord)), temp);
    if (temp.uid[0] != '\0') return i;
    i += direction;
  }
  return -1; 
}

void showUserAtIndex(int index) {
  UserRecord temp; EEPROM.get(EEPROM_START_ADDR + (index * sizeof(UserRecord)), temp); drawUserCard(index, temp);
}

void triggerAlarm() {
  digitalWrite(PIN_ALARM_LED, HIGH); tone(PIN_ALARM_SND, 1000); 
  delay(2000); noTone(PIN_ALARM_SND); digitalWrite(PIN_ALARM_LED, LOW);
}

void processAPIRequest(const char* payload, Stream& replyPort, const char* direction) {
  char buffer[40]; strncpy(buffer, payload, sizeof(buffer)-1);
  char* stage = strtok(buffer, ":"); char* parsedUid = strtok(NULL, ":"); char* parsedPin = strtok(NULL, "\r\n ");

  if (stage == NULL || parsedUid == NULL) return;

  UserRecord tempUser; int userEepromAddress = -1;
  for (int i = 0; i < MAX_USERS; i++) {
    int addr = EEPROM_START_ADDR + (i * sizeof(UserRecord)); EEPROM.get(addr, tempUser);
    if (tempUser.uid[0] != '\0' && strcmp(parsedUid, tempUser.uid) == 0) { userEepromAddress = addr; break; }
  }

  if (strcmp(stage, "1") == 0) {
    if (userEepromAddress == -1) {
      replyPort.println(F("E_UNK")); triggerAlarm(); serverLog(F("REJECTED"), F("Unknown Card"));
    } else {
      if (strcmp(direction, "ENTRANCE") == 0) {
        if (tempUser.isBlocked) { replyPort.println(F("E_BLK")); triggerAlarm(); serverLog(F("BLOCKED TRY"), tempUser.uid); } 
        else if (tempUser.isInside) { replyPort.println(F("E_IN")); triggerAlarm(); serverLog(F("ALREADY IN"), tempUser.uid); } 
        else { replyPort.println(F("OK")); }
      } 
      else if (strcmp(direction, "EXIT") == 0) {
        if (!tempUser.isInside) { replyPort.println(F("E_OUT")); triggerAlarm(); serverLog(F("ALREADY OUT"), tempUser.uid); } 
        else { replyPort.println(F("OK")); } 
      }
    }
  } 
  else if (strcmp(stage, "2") == 0 && parsedPin != NULL && userEepromAddress != -1) {
    if (hashPIN(parsedPin) == tempUser.pinHash) {
      replyPort.println(F("OPEN"));
      if (strcmp(direction, "ENTRANCE") == 0) tempUser.isInside = true;
      else if (strcmp(direction, "EXIT") == 0) tempUser.isInside = false; 
      
      EEPROM.put(userEepromAddress, tempUser);
      serverLog(F("ACCESS GRANTED"), tempUser.uid);
      doorLock.write(90); delay(3000); doorLock.write(0);
    } else {
      replyPort.println(F("E_PIN")); triggerAlarm(); serverLog(F("WRONG PIN"), tempUser.uid);
    }
  }

  if (currentState == MODE_NORMAL) logToScreen(F("STATUS: SECURE"), F("Awaiting requests..."));
}

void setup() {
  DEBUG_PORT.begin(9600); TERMINAL_IN.begin(9600); TERMINAL_OUT.begin(9600); 
  pinMode(PIN_ALARM_LED, OUTPUT); pinMode(PIN_ALARM_SND, OUTPUT);
  doorLock.attach(PIN_SERVO); doorLock.write(0);
  Wire.begin(); if(!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) display.begin(SSD1306_SWITCHCAPVCC, 0x3D);
  initEEPROM(); logToScreen(F("STATUS: SECURE"), F("Awaiting requests..."));
}

void loop() {
  if (TERMINAL_IN.available() > 0) {
    char incoming[40]; size_t len = TERMINAL_IN.readBytesUntil('\n', incoming, sizeof(incoming)-1); incoming[len] = '\0';
    for(int i = len - 1; i >= 0; i--) { if(incoming[i] == '\r' || incoming[i] == ' ') incoming[i] = '\0'; else break; }
    processAPIRequest(incoming, TERMINAL_IN, "ENTRANCE");
  }

  if (TERMINAL_OUT.available() > 0) {
    char incoming[40]; size_t len = TERMINAL_OUT.readBytesUntil('\n', incoming, sizeof(incoming)-1); incoming[len] = '\0';
    for(int i = len - 1; i >= 0; i--) { if(incoming[i] == '\r' || incoming[i] == ' ') incoming[i] = '\0'; else break; }
    processAPIRequest(incoming, TERMINAL_OUT, "EXIT");
  }

  if (DEBUG_PORT.available() > 0) {
    char incoming[30]; size_t len = DEBUG_PORT.readBytesUntil('\n', incoming, sizeof(incoming)-1); incoming[len] = '\0';
    for(int i = len - 1; i >= 0; i--) { if(incoming[i] == '\r' || incoming[i] == ' ') incoming[i] = '\0'; else break; }

    if (currentState == MODE_NORMAL) {
      UserRecord masterAdmin; EEPROM.get(EEPROM_START_ADDR, masterAdmin);
      if (strcmp(incoming, masterAdmin.uid) == 0) {
        adminPinIndex = 0; adminPinBuffer[0] = '\0';
        logToScreen(F("ADMIN DETECTED"), F("Enter PIN:"));
        currentState = MODE_AUTH;
      }
    } 
    else if (currentState == MODE_ADD_USER_CARD) {
      bool exists = false;
      for (int i = 0; i < MAX_USERS; i++) {
        UserRecord temp; EEPROM.get(EEPROM_START_ADDR + (i * sizeof(UserRecord)), temp);
        if (strcmp(temp.uid, incoming) == 0) { exists = true; break; }
      }
      if (exists) {
        logToScreen(F("ERROR"), F("UID Already Exists!")); delay(2000); currentState = MODE_ADMIN_MENU; drawAdminMenu();
      } else {
        strncpy(newUserUid, incoming, 5); newUserUid[5] = '\0';
        adminPinIndex = 0; adminPinBuffer[0] = '\0'; firstPinBuffer[0] = '\0';
        logToScreen(F("CARD SCANNED"), F("Enter New PIN:"));
        currentState = MODE_ADD_USER_PIN;
      }
    }
    else if (currentState == MODE_SCAN_EDIT_WAIT) {
      bool found = false;
      for (int i = 1; i < MAX_USERS; i++) { 
        int addr = EEPROM_START_ADDR + (i * sizeof(UserRecord));
        UserRecord temp; EEPROM.get(addr, temp);
        if (strcmp(temp.uid, incoming) == 0) {
          found = true; editTargetIndex = i; currentState = MODE_SCAN_EDIT_ACTION; drawScanEditMenu(temp); break;
        }
      }
      if (!found) {
        logToScreen(F("ERROR"), F("User Not Found!")); delay(2000); currentState = MODE_ADMIN_MENU; drawAdminMenu();
      }
    }
  }

  char key = keypad.getKey();
  if (key) {
    switch (currentState) {
      case MODE_NORMAL: break;

      case MODE_AUTH:
        if (key == '#') {
          currentState = MODE_NORMAL; logToScreen(F("STATUS: SECURE"), F("Awaiting requests..."));
        } else if (key != '*' && adminPinIndex < 4) {
          adminPinBuffer[adminPinIndex++] = key; adminPinBuffer[adminPinIndex] = '\0';
          char stars[5] = {0}; for(uint8_t i = 0; i < adminPinIndex; i++) stars[i] = '*'; logToScreen(F("ADMIN DETECTED"), stars);
          if (adminPinIndex == 4) {
            UserRecord masterAdmin; EEPROM.get(EEPROM_START_ADDR, masterAdmin);
            if (hashPIN(adminPinBuffer) == masterAdmin.pinHash) { currentState = MODE_ADMIN_MENU; drawAdminMenu(); } 
            else { logToScreen(F("ACCESS DENIED"), F("Wrong PIN")); delay(2000); currentState = MODE_NORMAL; logToScreen(F("STATUS: SECURE"), F("Awaiting requests...")); }
          }
        }
        break;

      case MODE_ADMIN_MENU:
        if (key == '1') { currentState = MODE_ADD_USER_CARD; logToScreen(F("ADD USER:"), F("Scan NEW card")); } 
        else if (key == '2') {
          browseIndex = findNextUser(0, 1);
          if (browseIndex == -1) { logToScreen(F("DATABASE"), F("Only Admin inside")); delay(2000); drawAdminMenu(); } 
          else { currentState = MODE_BROWSE_USERS; showUserAtIndex(browseIndex); }
        } 
        else if (key == '3') { currentState = MODE_SCAN_EDIT_WAIT; logToScreen(F("SCAN & EDIT:"), F("Scan target card")); } 
        else if (key == '#') { currentState = MODE_NORMAL; logToScreen(F("STATUS: SECURE"), F("Awaiting requests...")); }
        break;

      case MODE_ADD_USER_CARD:
      case MODE_SCAN_EDIT_WAIT:
        if (key == '#') { currentState = MODE_ADMIN_MENU; drawAdminMenu(); }
        break;

      case MODE_BROWSE_USERS:
        if (key == '6') {
          int next = findNextUser(browseIndex, 1); if (next != -1) { browseIndex = next; showUserAtIndex(browseIndex); }
        } else if (key == '4') {
          int prev = findNextUser(browseIndex, -1); if (prev != -1) { browseIndex = prev; showUserAtIndex(browseIndex); }
        } else if (key == '2') {
          UserRecord temp; EEPROM.get(EEPROM_START_ADDR + (browseIndex * sizeof(UserRecord)), temp);
          if (temp.isInside) {
            logToScreen(F("ERROR:"), F("User is INSIDE!")); delay(2000); showUserAtIndex(browseIndex);
          } else {
            deleteTargetIndex = browseIndex; currentState = MODE_CONFIRM_DELETE; drawConfirmDeleteMenu();
          }
        } else if (key == '3') {
          UserRecord temp; EEPROM.get(EEPROM_START_ADDR + (browseIndex * sizeof(UserRecord)), temp);
          temp.isBlocked = !temp.isBlocked; EEPROM.put(EEPROM_START_ADDR + (browseIndex * sizeof(UserRecord)), temp);
          showUserAtIndex(browseIndex); 
        } else if (key == '#') { currentState = MODE_ADMIN_MENU; drawAdminMenu(); }
        break;

      case MODE_SCAN_EDIT_ACTION:
        if (key == '1') {
          UserRecord temp; EEPROM.get(EEPROM_START_ADDR + (editTargetIndex * sizeof(UserRecord)), temp);
          if (temp.isInside) {
            logToScreen(F("ERROR:"), F("User is INSIDE!")); delay(2000); drawScanEditMenu(temp);
          } else {
            deleteTargetIndex = editTargetIndex; currentState = MODE_CONFIRM_DELETE; drawConfirmDeleteMenu();
          }
        } else if (key == '2') {
          UserRecord temp; EEPROM.get(EEPROM_START_ADDR + (editTargetIndex * sizeof(UserRecord)), temp);
          temp.isBlocked = !temp.isBlocked; EEPROM.put(EEPROM_START_ADDR + (editTargetIndex * sizeof(UserRecord)), temp);
          drawScanEditMenu(temp); 
        } else if (key == '#') { currentState = MODE_ADMIN_MENU; drawAdminMenu(); }
        break;

      case MODE_CONFIRM_DELETE:
        if (key == '1') {
          UserRecord temp; EEPROM.get(EEPROM_START_ADDR + (deleteTargetIndex * sizeof(UserRecord)), temp);
          temp.uid[0] = '\0'; EEPROM.put(EEPROM_START_ADDR + (deleteTargetIndex * sizeof(UserRecord)), temp);
          logToScreen(F("SUCCESS"), F("User Deleted")); delay(1500);
          currentState = MODE_ADMIN_MENU; drawAdminMenu();
        } else if (key == '#') {
          currentState = MODE_ADMIN_MENU; drawAdminMenu();
        }
        break;

      case MODE_ADD_USER_PIN:
        if (key == '#') { currentState = MODE_ADMIN_MENU; drawAdminMenu(); } 
        else if (key == '*') { adminPinIndex = 0; adminPinBuffer[0] = '\0'; logToScreen(F("CARD SCANNED"), F("Enter New PIN:")); } 
        else if (adminPinIndex < 4) {
          adminPinBuffer[adminPinIndex++] = key; adminPinBuffer[adminPinIndex] = '\0';
          char stars[5] = {0}; for(uint8_t i = 0; i < adminPinIndex; i++) stars[i] = '*'; logToScreen(F("NEW PIN"), stars);
          if (adminPinIndex == 4) {
            strcpy(firstPinBuffer, adminPinBuffer); adminPinIndex = 0; adminPinBuffer[0] = '\0';
            currentState = MODE_ADD_USER_PIN_CONFIRM; logToScreen(F("CONFIRM PIN:"), F(""));
          }
        }
        break;

      case MODE_ADD_USER_PIN_CONFIRM:
        if (key == '#') { currentState = MODE_ADMIN_MENU; drawAdminMenu(); } 
        else if (key == '*') { adminPinIndex = 0; adminPinBuffer[0] = '\0'; logToScreen(F("CONFIRM PIN:"), F("")); } 
        else if (adminPinIndex < 4) {
          adminPinBuffer[adminPinIndex++] = key; adminPinBuffer[adminPinIndex] = '\0';
          char stars[5] = {0}; for(uint8_t i = 0; i < adminPinIndex; i++) stars[i] = '*'; logToScreen(F("CONFIRM PIN:"), stars);
          
          if (adminPinIndex == 4) {
            if (strcmp(adminPinBuffer, firstPinBuffer) == 0) {
              for (int i = 1; i < MAX_USERS; i++) {
                int addr = EEPROM_START_ADDR + (i * sizeof(UserRecord)); UserRecord temp; EEPROM.get(addr, temp);
                if (temp.uid[0] == '\0') {
                  UserRecord newUser; strncpy(newUser.uid, newUserUid, 5); newUser.uid[5] = '\0';
                  newUser.pinHash = hashPIN(adminPinBuffer); newUser.isInside = false; newUser.isBlocked = false;
                  EEPROM.put(addr, newUser); logToScreen(F("SUCCESS"), F("User added!")); delay(2000); break;
                }
              }
              currentState = MODE_ADMIN_MENU; drawAdminMenu();
            } else {
              logToScreen(F("ERROR:"), F("PIN Mismatch!")); delay(2000);
              adminPinIndex = 0; adminPinBuffer[0] = '\0'; firstPinBuffer[0] = '\0';
              currentState = MODE_ADD_USER_PIN; logToScreen(F("CARD SCANNED"), F("Enter New PIN:"));
            }
          }
        }
        break;
    }
  }
}