/*
 Project: Medibot
 Module: Medication Management & Automated Dispensing
 Controller: ESP32 DevKit V1
 
 Features:
 - RTC based medication scheduling
 - Wi-Fi time synchronisation using NTP
 - RFID based cartridge identification
 - Medicine database and expiry checking
 - Servo controlled medication dispensing
 - OLED display and reminder alerts
 - Pushbutton based user acknowledgement
 - Normal scheduling and demonstration modes
 
 Hardware:
 DS3231, RC522, PCA9685, 3x SG90, 1x MG90S,
 SPI OLED, Buzzer and KY-011 LED.
 
 Note: Educational prototype. Test using dummy tablets only.
*/

#include <SPI.h>
#include <Wire.h>
#include <MFRC522.h>

#include <WiFi.h>
#include <time.h>

#include <RTClib.h>

#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

#include <Adafruit_PWMServoDriver.h>



// WIFI CONFIGURATION
const char* ssid = "YOUR_WIFI_NAME";
const char* password = "YOUR_WIFI_PASSWORD";

const long GMT_OFFSET = 19800;
const int DAYLIGHT_OFFSET = 0;

const char* NTP_SERVER = "pool.ntp.org";

// I2C
#define I2C_SDA 21
#define I2C_SCL 22

// SPI
#define SPI_SCK  18
#define SPI_MISO 19
#define SPI_MOSI 23

// RFID RC522 (shares SPI bus with OLED)
#define RFID_SS  5
#define RFID_RST 14

// OLED
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64

#define OLED_DC    26
#define OLED_CS    27
#define OLED_RESET 25

// Alert system
#define BUZZER_PIN 4
#define RED_PIN 32
#define GREEN_PIN 33
#define BUTTON_PIN 13


// HARDWARE OBJECTS

// Initialize RTC, OLED, RFID and servo driver objects
RTC_DS3231 rtc;

Adafruit_PWMServoDriver pwm =
  Adafruit_PWMServoDriver(0x40);

Adafruit_SSD1306 display(
  SCREEN_WIDTH,
  SCREEN_HEIGHT,
  &SPI,
  OLED_DC,
  OLED_RESET,
  OLED_CS
);

// RFID reader object
MFRC522 mfrc522(RFID_SS, RFID_RST);

// MEDIBOT OPERATING MODE

// 0 = Normal medication schedule
// 1 = Prototype demonstration mode
#define DEMO_MODE 1


// Five-minute demonstration interval
const unsigned long DEMO_INTERVAL = 5UL * 60UL * 1000UL;

// Demo tracking variables
int demoScheduleIndex = 0;

unsigned long nextDemoReminderMs = 0;

// MEDICATION SCHEDULE

// Define medication timings and required cartridges
const uint8_t CART_T1 = 0x01;  // Cartridge 1 - Channel 0
const uint8_t CART_T2 = 0x02;  // Cartridge 2 - Channel 1
const uint8_t CART_T3 = 0x04;  // Cartridge 3 - Channel 2


// Schedule structure
struct DoseSchedule {

  const char* name;

  int hour;
  int minute;

  uint8_t cartridgeMask;

};


// Three medication schedules

const DoseSchedule medicationSchedule[3] = {

  {"MORNING", 8, 30, CART_T1 | CART_T2 | CART_T3},

  {"AFTERNOON", 13, 0, CART_T2},

  {"NIGHT", 19, 0, CART_T1 | CART_T3}

};


// Number of schedules

const int SCHEDULE_COUNT = 3;


// Daily reminder tracking

bool doseTriggered[3] = {false, false, false};

int32_t lastScheduleDate = -1;

// RFID CARTRIDGE IDENTIFICATION

// Map registered RFID UIDs to medication cartridges
struct RFIDCard {
  const char* name;
  byte uid[7];
  uint8_t cartridgeMask;
};

// These are the three cartridge sticker UIDs read during earlier testing.
RFIDCard rfidCards[] = {
  {"CARTRIDGE 1", {0x04, 0x85, 0xE5, 0x49, 0xBC, 0x2A, 0x81}, CART_T1},
  {"CARTRIDGE 2", {0x04, 0x79, 0xE5, 0x49, 0xBC, 0x2A, 0x81}, CART_T2},
  {"CARTRIDGE 3", {0x04, 0x4F, 0xE5, 0x49, 0xBC, 0x2A, 0x81}, CART_T3}
};

const byte RFID_CARD_COUNT = sizeof(rfidCards) / sizeof(rfidCards[0]);
const unsigned long RFID_DISPLAY_MS = 3000;


// PROTOTYPE MEDICINE DATABASE

// These are fictional test records. They are NOT medication advice.
// Replace the name, prescribed dose and expiry with clinician-/label-verified
// information before any real-world use. Test dispensing with dummy tablets only.

struct MedicineInfo {
  const char* name;
  const char* strength;
  byte expiryMonth;
  int expiryYear;
};
// Array positions: 0 = T1, 1 = T2, 2 = T3.
// Example expiry dates are deliberately set in the future for bench testing.

MedicineInfo medicineDatabase[3] = {

  {"MEDICINE A", "500 mg", 12, 2027},

  {"MEDICINE B", "10 mg", 6, 2028},

  {"MEDICINE C", "75 mg", 12, 2027}

};


char rfidDisplayText[24] = "";
int rfidDisplayMedicineIndex = -1;
bool rfidDisplayRecordExpired = false;
bool rfidDisplayRecordComplete = false;
bool rfidDisplayActive = false;
unsigned long rfidDisplayUntil = 0;


// SERVO CONTROL

// Control servo positions through PCA9685
void servoState(int channel, int pulseUs) {

  if (channel < 0 || channel > 3) {
    return;
  }

  pwm.writeMicroseconds(channel, pulseUs);

}


// OLED MESSAGE

// Display system messages and medication information
void showMessage(
  const char* message,
  int x,
  int y,
  int size
) {

  // Keep the RFID reader deselected while the OLED uses the shared SPI bus.
  digitalWrite(RFID_SS, HIGH);

  display.clearDisplay();

  display.setTextColor(SSD1306_WHITE);

  display.setTextSize(size);

  display.setCursor(x, y);

  display.println(message);

  display.display();

}

// RFID READING AND OLED RESULT

// Reads one RFID sticker and identifies which cartridge it represents.
// Returns false when no new tag is presented.
bool readCartridgeSticker(uint8_t &cartridgeMask, const char* &cardName) {

  // OLED and RC522 share SPI. Deselect OLED while reading the RC522.
  digitalWrite(OLED_CS, HIGH);

  if (!mfrc522.PICC_IsNewCardPresent()) {
    return false;
  }

  if (!mfrc522.PICC_ReadCardSerial()) {
    return false;
  }

  cartridgeMask = 0;
  cardName = "UNKNOWN CARD";

  if (mfrc522.uid.size == 7) {

    for (byte i = 0; i < RFID_CARD_COUNT; i++) {

      bool match = true;

      for (byte j = 0; j < 7; j++) {
        if (mfrc522.uid.uidByte[j] != rfidCards[i].uid[j]) {
          match = false;
          break;
        }
      }

      if (match) {
        cartridgeMask = rfidCards[i].cartridgeMask;
        cardName = rfidCards[i].name;
        break;
      }
    }
  }

  // End this card transaction. The user must remove the sticker
  // before presenting the next one.
  mfrc522.PICC_HaltA();
  mfrc522.PCD_StopCrypto1();

  return true;
}


void checkRFID() {

  uint8_t cartridgeMask = 0;
  const char* cardName = "UNKNOWN CARD";

  if (!readCartridgeSticker(cartridgeMask, cardName)) {
    return;
  }

  snprintf(rfidDisplayText, sizeof(rfidDisplayText), "%s", cardName);
  rfidDisplayMedicineIndex = cartridgeIndexFromMask(cartridgeMask);
  rfidDisplayRecordComplete = medicineRecordIsComplete(rfidDisplayMedicineIndex);
  rfidDisplayRecordExpired = rfidDisplayRecordComplete && medicineIsExpired(rfidDisplayMedicineIndex);
  rfidDisplayActive = true;
  rfidDisplayUntil = millis() + RFID_DISPLAY_MS;

  if (cartridgeMask != 0) {
    Serial.print("REGISTERED: ");
    Serial.println(cardName);

    if (rfidDisplayRecordComplete) {
      Serial.print("MEDICINE: ");
      Serial.println(medicineDatabase[rfidDisplayMedicineIndex].name);
      Serial.print("DOSE: ");
      Serial.println(medicineDatabase[rfidDisplayMedicineIndex].strength);
      Serial.print("EXPIRY: ");
      Serial.print(medicineDatabase[rfidDisplayMedicineIndex].expiryMonth);
      Serial.print("/");
      Serial.println(medicineDatabase[rfidDisplayMedicineIndex].expiryYear);
      Serial.println(rfidDisplayRecordExpired ? "STATUS: EXPIRED - LOCKED" : "STATUS: RECORD VALID");
    } else {
      Serial.println("STATUS: MEDICINE RECORD INCOMPLETE");
    }
  } else {
    Serial.println("UNKNOWN RFID CARD - NOT ACCEPTED");
  }
}


bool isRFIDDisplayActive() {

  if (!rfidDisplayActive) {
    return false;
  }

  // Signed subtraction handles millis() rollover for this short timeout.
  if ((int32_t)(millis() - rfidDisplayUntil) >= 0) {
    rfidDisplayActive = false;
    return false;
  }

  return true;
}


void showRFIDResult() {

  digitalWrite(RFID_SS, HIGH);

  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(0, 0);

  if (rfidDisplayMedicineIndex < 0) {
    display.println("UNKNOWN RFID CARD");
    display.setCursor(0, 24);
    display.println("NOT REGISTERED");
  } else if (!rfidDisplayRecordComplete) {
    display.println(rfidDisplayText);
    display.setCursor(0, 20);
    display.println("MEDICINE DATA MISSING");
  } else {
    int index = rfidDisplayMedicineIndex;
    display.println(rfidDisplayText);
    display.setCursor(0, 14);
    display.print("MED: ");
    display.println(medicineDatabase[index].name);
    display.setCursor(0, 28);
    display.print("DOSE: ");
    display.println(medicineDatabase[index].strength);
    display.setCursor(0, 42);
    display.print("EXP: ");
    display.print(medicineDatabase[index].expiryMonth);
    display.print("/");
    display.println(medicineDatabase[index].expiryYear);
    display.setCursor(0, 56);
    display.println(rfidDisplayRecordExpired ? "EXPIRED - LOCKED" : "RECORD VALID");
  }

  display.display();
}


// Display the next cartridge sticker required for the current dose.
void showNextCartridgePrompt(uint8_t requiredMask, uint8_t verifiedMask) {

  if ((requiredMask & CART_T1) && !(verifiedMask & CART_T1)) {
    showMessage("SCAN T1 STICKER", 0, 20, 1);
  }
  else if ((requiredMask & CART_T2) && !(verifiedMask & CART_T2)) {
    showMessage("SCAN T2 STICKER", 0, 20, 1);
  }
  else if ((requiredMask & CART_T3) && !(verifiedMask & CART_T3)) {
    showMessage("SCAN T3 STICKER", 0, 20, 1);
  }
}


// Do not allow dispensing until every cartridge required by this
// schedule has been identified by its registered RFID sticker.
bool verifyRequiredCartridges(uint8_t requiredMask) {

  if ((requiredMask & 0x07) == 0) {
    Serial.println("ERROR: No cartridges assigned to this dose.");
    showMessage("NO CARTRIDGES", 0, 20, 1);
    return false;
  }

  // Check medicine name, dose record, RTC date and expiry before RFID scans.
  if (!checkRequiredMedicineRecords(requiredMask)) {
    Serial.println("Medicine/expiry pre-check failed. Dispensing locked.");
    beep();
    return false;
  }

  uint8_t verifiedMask = 0;

  Serial.println("Cartridge verification started.");
  Serial.println("Scan each required cartridge sticker.");

  showNextCartridgePrompt(requiredMask, verifiedMask);

  while ((verifiedMask & requiredMask) != requiredMask) {

    uint8_t scannedMask = 0;
    const char* scannedName = "UNKNOWN CARD";

    // Wait until a sticker is presented.
    if (!readCartridgeSticker(scannedMask, scannedName)) {
      delay(20);
      continue;
    }

    if (scannedMask == 0) {

      Serial.println("Rejected: unknown RFID sticker.");
      showMessage("UNKNOWN CARD", 0, 20, 1);
      beep();
      delay(500);
    }
    else if ((scannedMask & requiredMask) == 0) {

      Serial.print("Rejected: ");
      Serial.print(scannedName);
      Serial.println(" is not required for this dose.");

      showMessage("WRONG CARTRIDGE", 0, 20, 1);
      beep();
      delay(700);
    }
    else if ((verifiedMask & scannedMask) != 0) {

      Serial.print(scannedName);
      Serial.println(" was already verified.");

      showMessage("ALREADY VERIFIED", 0, 20, 1);
      delay(700);
    }
    else {

      // This is a registered cartridge and it belongs to this dose.
      // Show the medicine information stored for that cartridge.
      int medicineIndex = cartridgeIndexFromMask(scannedMask);

      if (medicineIndex < 0 || medicineIsExpired(medicineIndex)) {
        Serial.println("BLOCKED: Medicine record invalid or expired.");
        showMessage("MEDICINE EXPIRED", 0, 20, 1);
        beep();
        delay(700);
        return false;
      }

      verifiedMask |= scannedMask;

      Serial.print("VERIFIED: T");
      Serial.print(medicineIndex + 1);
      Serial.print(" - ");
      Serial.println(medicineDatabase[medicineIndex].name);

      showMedicineDetails(medicineIndex);
      beep();
      delay(1500);
    }

    // Ask for the next required sticker if verification is incomplete.
    if ((verifiedMask & requiredMask) != requiredMask) {
      showNextCartridgePrompt(requiredMask, verifiedMask);
    }
  }

  Serial.println("ALL REQUIRED CARTRIDGES VERIFIED.");
  showMessage("ALL VERIFIED", 0, 20, 2);
  setColour(0, 255);
  beep();
  delay(1000);
  setColour(255, 0);

  return true;
}

// MEDICINE DATABASE / EXPIRY CHECKS

// Validate medicine records and expiry dates
int cartridgeIndexFromMask(uint8_t cartridgeMask) {
  if (cartridgeMask == CART_T1) return 0;
  if (cartridgeMask == CART_T2) return 1;
  if (cartridgeMask == CART_T3) return 2;
  return -1;
}

bool medicineRecordIsComplete(int index) {
  if (index < 0 || index >= 3) return false;
  if (medicineDatabase[index].name == nullptr || medicineDatabase[index].name[0] == '\0') return false;
  if (medicineDatabase[index].strength == nullptr || medicineDatabase[index].strength[0] == '\0') return false;
  if (medicineDatabase[index].expiryMonth < 1 || medicineDatabase[index].expiryMonth > 12) return false;
  if (medicineDatabase[index].expiryYear < 2025 || medicineDatabase[index].expiryYear > 2099) return false;
  return true;
}

bool medicineIsExpired(int index) {
  if (!medicineRecordIsComplete(index)) return true;

  DateTime now = rtc.now();

  // Fail closed if the RTC date is clearly not set.
  if (now.year() < 2025 || now.year() > 2099) return true;

  const int expiryYear = medicineDatabase[index].expiryYear;
  const int expiryMonth = medicineDatabase[index].expiryMonth;

  // An expiry label showing MM/YYYY is treated as valid through the final
  // day of that month. It becomes expired in the following month.
  if (now.year() > expiryYear) return true;
  if (now.year() == expiryYear && now.month() > expiryMonth) return true;
  return false;
}

void showMedicineDetails(int index) {
  if (index < 0 || index >= 3) return;

  char expiryText[16];
  snprintf(expiryText, sizeof(expiryText), "EXP: %02u/%04d",
           medicineDatabase[index].expiryMonth,
           medicineDatabase[index].expiryYear);

  digitalWrite(RFID_SS, HIGH);
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.println(medicineDatabase[index].name);
  display.setCursor(0, 16);
  display.print("DOSE: ");
  display.println(medicineDatabase[index].strength);
  display.setCursor(0, 32);
  display.println(expiryText);
  display.setCursor(0, 48);
  display.println("RECORD VALID");
  display.display();
}

// Check all medicines required for this dose before asking for RFID scans.
// If any record is incomplete, the RTC date is invalid, or a medicine is
// expired, the dispensing workflow is stopped.
bool checkRequiredMedicineRecords(uint8_t requiredMask) {
  DateTime now = rtc.now();

  if (now.year() < 2025 || now.year() > 2099) {
    Serial.println("BLOCKED: RTC date is not valid for expiry checking.");
    showMessage("CHECK RTC DATE", 0, 20, 1);
    return false;
  }

  for (int index = 0; index < 3; index++) {
    uint8_t bit = (1 << index);
    if ((requiredMask & bit) == 0) continue;

    if (!medicineRecordIsComplete(index)) {
      Serial.print("BLOCKED: Medicine record missing for T");
      Serial.println(index + 1);
      showMessage("MED RECORD MISSING", 0, 20, 1);
      return false;
    }

    if (medicineIsExpired(index)) {
      Serial.print("BLOCKED: Expired medicine in T");
      Serial.println(index + 1);
      showMessage("MEDICINE EXPIRED", 0, 20, 1);
      return false;
    }
  }

  return true;
}

// LED CONTROL
void setColour(int redValue, int greenValue) {

  analogWrite(RED_PIN, redValue);

  analogWrite(GREEN_PIN, greenValue);

}

// BUZZER
void beep() {

  tone(BUZZER_PIN, 1000);

  delay(150);

  noTone(BUZZER_PIN);

  delay(300);

}

// GROUPED MEDICATION DISPENSING

// Release selected cartridges and operate final dispensing mechanism
void dispenseDoseGroup(uint8_t cartridgeMask) {

  // Check whether a valid cartridge is selected

  if ((cartridgeMask & 0x07) == 0) {
    return;
  }

  servoState(3, 2160); // MG90S - INITIAL POSITION

  delay(1000);


  // SELECTED CARTRIDGES

  for (int channel = 0; channel < 3; channel++) {

    // Check whether this cartridge is selected

    if (cartridgeMask & (1 << channel)) {

      char message[25];

      snprintf(
        message,
        sizeof(message),
        "RELEASING T%d",
        channel + 1
      );

      Serial.println(message);

      showMessage(message, 0, 20, 2);


      // Open cartridge

      servoState(channel, 500);

      delay(4000);


      // Close cartridge

      servoState(channel, 2278);

      delay(1000);

    }

  }

  // FINAL DISPENSING - MG90S

  showMessage("FINAL DISPENSING", 0, 20, 1);

  servoState(3, 1750);

  delay(4000);


  // Return MG90S

  servoState(3, 2160);

  delay(1000);


  // COMPLETION

  showMessage("DOSE COMPLETE", 0, 20, 2);

  setColour(0, 255);

  delay(2000);

  setColour(0, 0);

  Serial.println("Grouped dispensing complete!");

}

// REMINDER HANDLING

// Handle cartridge verification, acknowledgement and dispensing
void handleReminder(uint8_t cartridgeMask, const char* doseName) {

  // Activate reminder alert.
  setColour(255, 0);
  showMessage(doseName, 0, 20, 2);
  delay(1500);

  // STEP 1: Verify the correct cartridge stickers for this dose.
  showMessage("VERIFY CARTRIDGES", 0, 20, 1);
  Serial.println("Reminder started. Cartridge verification is required.");
  beep();

  if (!verifyRequiredCartridges(cartridgeMask)) {
    setColour(0, 0);
    showMessage("VERIFICATION FAIL", 0, 20, 1);
    return;
  }

  // STEP 2: Only after all required stickers pass, ask for button acknowledgement.
  showMessage("PUSH BUTTON", 0, 20, 2);
  Serial.println("All required cartridge stickers verified.");
  Serial.println("Waiting for button acknowledgement...");
  beep();

  while (digitalRead(BUTTON_PIN) == HIGH) {
    delay(10);
  }

  delay(30);

  if (digitalRead(BUTTON_PIN) == LOW) {
    Serial.println("Button acknowledged.");
    showMessage("ACKNOWLEDGED", 0, 20, 1);

    while (digitalRead(BUTTON_PIN) == LOW) {
      delay(10);
    }

    delay(300);
  }

  setColour(0, 0);

  // Re-check expiry immediately before operating the servos.
  if (!checkRequiredMedicineRecords(cartridgeMask)) {
    Serial.println("Dispensing blocked by final medicine/expiry check.");
    showMessage("DISPENSING LOCKED", 0, 20, 1);
    setColour(255, 0);
    beep();
    delay(1500);
    setColour(0, 0);
    return;
  }

  // STEP 3: Start dispensing only after verification, acknowledgement
  // and the final medicine/expiry check.
  dispenseDoseGroup(cartridgeMask);
}

// Synchronise DS3231 with NTP time when Wi-Fi is available
void syncRTC() {

  WiFi.begin(ssid, password);

  Serial.println("Connecting to WiFi...");

  // Wait up to 10 seconds
  unsigned long startTime = millis();

  while (
    WiFi.status() != WL_CONNECTED &&
    millis() - startTime < 10000
  ) {
    delay(250);
    Serial.print(".");
  }

  Serial.println();

  // Check WiFi connection
  if (WiFi.status() == WL_CONNECTED) {

    Serial.println("WiFi connected!");

    // Configure NTP
    configTime(
      GMT_OFFSET,
      DAYLIGHT_OFFSET,
      NTP_SERVER
    );

    struct tm timeInfo;

    // Get internet time
    if (getLocalTime(&timeInfo, 10000)) {

      // Update DS3231
      rtc.adjust(DateTime(
        timeInfo.tm_year + 1900,
        timeInfo.tm_mon + 1,
        timeInfo.tm_mday,
        timeInfo.tm_hour,
        timeInfo.tm_min,
        timeInfo.tm_sec
      ));

      Serial.println("RTC corrected using NTP!");

    } else {

      Serial.println("NTP time unavailable.");

    }

  } else {

    Serial.println("WiFi unavailable. Using RTC time.");

  }

  // WiFi no longer needed for this approach
  WiFi.disconnect();
  WiFi.mode(WIFI_OFF);
}

// SETUP

// Initialize hardware and configure the operating mode
void setup() {

  Serial.begin(115200);


  // Start I2C
  Wire.begin(I2C_SDA, I2C_SCL);


  // Configure both SPI chip-select pins before starting the shared bus.
  pinMode(OLED_CS, OUTPUT);
  digitalWrite(OLED_CS, HIGH);

  pinMode(RFID_SS, OUTPUT);
  digitalWrite(RFID_SS, HIGH);

  // Start the shared SPI bus used by OLED and RC522.
  SPI.begin(
    SPI_SCK,
    SPI_MISO,
    SPI_MOSI,
    RFID_SS
  );


  // GPIO configuration
  pinMode(BUZZER_PIN, OUTPUT);

  pinMode(RED_PIN, OUTPUT);

  pinMode(GREEN_PIN, OUTPUT);

  pinMode(BUTTON_PIN, INPUT_PULLUP);


  noTone(BUZZER_PIN);

  setColour(0, 0);


  // OLED initialization
  if (!display.begin(SSD1306_SWITCHCAPVCC, 0, true, false)) {

    Serial.println("OLED initialization failed!");

    while (true) {
      delay(1000);
    }

  }


  // RFID initialization
  digitalWrite(OLED_CS, HIGH);
  digitalWrite(RFID_SS, HIGH);
  mfrc522.PCD_Init();
  Serial.println("RFID reader initialized.");
  mfrc522.PCD_DumpVersionToSerial();


  // RTC initialization
  if (!rtc.begin()) {

    Serial.println("RTC not detected!");

    showMessage("RTC ERROR", 0, 20, 2);

    while (true) {
      delay(1000);
    }

  }


  // RTC power check
  if (rtc.lostPower()) {

    Serial.println("RTC lost power!");

    rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));

    Serial.println("RTC time updated!");

  }

  // Synchronize RTC using Wi-Fi and NTP
  syncRTC();

  // PCA9685 initialization
  pwm.begin();

  pwm.setPWMFreq(50);


  delay(10);


  showMessage("MEDIBOT READY", 0, 20, 2);

  Serial.println("Medibot initialization complete!");

// DEMO MODE INITIALIZATION

#if DEMO_MODE

  nextDemoReminderMs = millis();

  Serial.println("DEMO MODE ACTIVE");

  Serial.println("First demo starts immediately.");

#else

  Serial.println("NORMAL MEDICATION MODE ACTIVE");

#endif

}

// MAIN LOOP

// Update clock, check RFID and process medication schedules
void loop() {
  // 1. READ RTC TIME

  DateTime now = rtc.now();

  // 2. FORMAT CLOCK TIME

  char timeText[9];

  snprintf(
    timeText,
    sizeof(timeText),
    "%02d:%02d:%02d",
    now.hour(),
    now.minute(),
    now.second()
  );

  char dateText[11];

  snprintf(
    dateText,
    sizeof(dateText),
    "%02d/%02d/%04d",
    now.day(),
    now.month(),
    now.year()
  );

  // 3. CALCULATE CURRENT DATE

  int32_t currentDate =
    now.year() * 10000L +
    now.month() * 100L +
    now.day();

  // 4. RFID SCAN + OLED DISPLAY

  // Check for a sticker scan during normal loop operation.
  checkRFID();

  if (isRFIDDisplayActive()) {

    // Show the identified cartridge name for three seconds.
    showRFIDResult();

  } else {

    // Otherwise, show the normal RTC clock screen.
    digitalWrite(RFID_SS, HIGH);

    display.clearDisplay();

    display.setTextColor(SSD1306_WHITE);

    // Heading
    display.setTextSize(1);
    display.setCursor(5, 0);
    display.println("MEDIBOT CLOCK");

    // Time
    display.setTextSize(2);
    display.setCursor(5, 22);
    display.println(timeText);

    // Date
    display.setTextSize(1);
    display.setCursor(5, 52);
    display.println(dateText);

    display.display();
  }

  // 5. SERIAL MONITOR

  Serial.println(timeText);

  // 6. MEDICATION SCHEDULING

  #if DEMO_MODE

  // PROTOTYPE DEMONSTRATION MODE

  if ( demoScheduleIndex < SCHEDULE_COUNT && (int32_t)(millis() - nextDemoReminderMs) >= 0) {
    
    int index = demoScheduleIndex; // Get current schedule index

    Serial.println("Demo reminder triggered");

    // Start selected medication schedule
    handleReminder(medicationSchedule[index].cartridgeMask, medicationSchedule[index].name);

    demoScheduleIndex++; // Move to the next schedule

    // Check whether another schedule remains
    if (demoScheduleIndex < SCHEDULE_COUNT) {
      nextDemoReminderMs = millis() + DEMO_INTERVAL; // Set next reminder after five minutes

      Serial.println("Next demo in 5 minutes.");
    }
    else {
      showMessage("DEMO COMPLETE", 0, 20, 1); // All three schedules completed

      Serial.println("All demo schedules completed.");

    }

  }

  #else
  
  // NORMAL MEDICATION MODE

  // Check whether the date has changed
  if (currentDate != lastScheduleDate) {

    // Reset all three reminder flags
    for (int i = 0; i < SCHEDULE_COUNT; i++) {

      doseTriggered[i] = false;

    }
    lastScheduleDate = currentDate; // Store today's date
  }

  // Check all medication schedules
  for (int i = 0; i < SCHEDULE_COUNT; i++) {

    // Check whether this schedule should trigger
    if (
      !doseTriggered[i] &&
      now.hour() == medicationSchedule[i].hour &&
      now.minute() == medicationSchedule[i].minute
    ) {

      // Mark reminder as triggered
      doseTriggered[i] = true;
      Serial.print("Reminder: ");
      Serial.println(medicationSchedule[i].name);

      // Start grouped dispensing
      handleReminder(
        medicationSchedule[i].cartridgeMask,
        medicationSchedule[i].name
      );

      break; // Exit scheduling loop

    }

  }

  #endif

  // 7. LOOP DELAY

  delay(1000);

}
