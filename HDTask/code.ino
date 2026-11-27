
#include <Wire.h>
#include <Servo.h>
#include "HX711.h"
#include <FlashStorage.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

// ================= PIN CONNECTIONS =================

const int metalPin = 2;
const int rejectedServoPin = 3;
const int hx711DT = 4;
const int hx711SCK = 5;
const int startButtonPin = 8;
const int sortingButtonPin = 7;

const int redPin = 9;
const int greenPin = 10;
const int bluePin = 11;

const int recyclableServoPin = 12;
const int moisturePin = A1;


// ================= I2C SETTINGS =================

const int arduinoAddress = 8;

const unsigned long i2cTimeout = 5000;
const unsigned long sortingTimeout = 5000;


// ================= SENSOR CALIBRATION =================

const int dryValue = 1023;
const int wetValue = 0;

const float maximumWeight = 5000.0;


// ================= TIMING =================

const unsigned long servoTime = 1200;
const unsigned long calibrationTimeout = 30000;

const unsigned long sensorInterval = 100;
const unsigned long displayInterval = 2000;
const unsigned long debounceDelay = 50;
const unsigned long ledDebugInterval = 3000;


// ================= SERVO ANGLES =================

const int recyclableClosedAngle = 180;
const int rejectedClosedAngle = 180;

const int recyclableOpenAngle = 0;
const int rejectedOpenAngle = 90;


// ================= OBJECTS =================

Servo recyclableServo;
Servo rejectedServo;

HX711 scale;


// ================= CALIBRATION STORAGE =================

struct CalibrationData {
  uint32_t magic;
  float factor;
};

FlashStorage(calibrationStorage, CalibrationData);

const uint32_t calibrationMagic = 0xEC071ACE;

float calibrationFactor = 1.0;
bool weightCalibrated = false;


// ================= SENSOR VARIABLES =================

bool metalDetected = false;

int weightGrams = 0;
int moisturePercentage = 0;
int moistureRawValue = 0;

bool hx711Ready = false;


// ================= COMMUNICATION ERRORS =================

bool i2cFault = true;
bool sortingTimeoutFault = false;


// ================= SYSTEM VARIABLES =================

bool measuring = false;
bool sortingRequest = false;
bool commandReceived = false;

int receivedCommand = 0;

unsigned long sortingRequestTime = 0;
unsigned long lastI2CRequest = 0;
unsigned long lastSensorRead = 0;
unsigned long lastDisplayTime = 0;
unsigned long lastLEDStatusTime = 0;


// ================= BUTTON DEBOUNCING =================

bool lastStartReading = HIGH;
bool lastSortingReading = HIGH;

bool stableStartButton = HIGH;
bool stableSortingButton = HIGH;

unsigned long lastStartDebounceTime = 0;
unsigned long lastSortingDebounceTime = 0;


// ================= SERVO VARIABLES =================

bool servoMoving = false;
unsigned long servoStartTime = 0;

bool sortingLedActive = false;
unsigned long sortingLedStartTime = 0;


// ================= I2C VARIABLES =================

byte statusPacket[9];


// ================= LED VARIABLES =================

bool redState = false;
bool greenState = false;
bool blueState = false;

uint16_t lastReportedErrors = 65535;


// ==================================================
// ERROR HANDLING
// ==================================================

bool anyError() {

  return i2cFault ||
         sortingTimeoutFault;
}


uint16_t getErrorState() {

  uint16_t errors = 0;

  if (i2cFault) errors |= 8;
  if (sortingTimeoutFault) errors |= 32;

  return errors;
}


void reportErrors() {

  uint16_t currentErrors = getErrorState();

  if (currentErrors == lastReportedErrors) return;

  lastReportedErrors = currentErrors;

  if (currentErrors == 0) {
    Serial.println("All errors cleared.");
    return;
  }

  Serial.println();
  Serial.println("ERRORS DETECTED:");

  if (i2cFault)
    Serial.println("ERROR: Raspberry Pi I2C communication lost.");

  if (sortingTimeoutFault)
    Serial.println("ERROR: Sorting decision timed out.");

  Serial.println();
}


// ==================================================
// RGB LED
// ==================================================

void updateLED() {

  redState = false;
  greenState = false;
  blueState = false;

  // Turn off the sorting LED after 1.2 seconds.

  if (sortingLedActive &&
      millis() - sortingLedStartTime >= servoTime) {

    sortingLedActive = false;
  }

  // BLUE: Item detection is active.

  if (measuring) {

    blueState = true;
  }

  // GREEN: Sorting has been requested or is being performed.

  else if (sortingRequest || sortingLedActive) {

    greenState = true;
  }

  // IDLE: All LEDs remain OFF.

  digitalWrite(redPin, redState ? LOW : HIGH);
  digitalWrite(greenPin, greenState ? LOW : HIGH);
  digitalWrite(bluePin, blueState ? LOW : HIGH);
}


// ==================================================
// LED DIAGNOSTICS
// ==================================================

void displayLEDStatus() {

  if (millis() - lastLEDStatusTime < ledDebugInterval) {
    return;
  }

  lastLEDStatusTime = millis();

  Serial.println();
  Serial.println("========== LED DIAGNOSTICS ==========");

  Serial.print("Measurement Active: ");
  Serial.println(measuring);

  Serial.print("Sorting Request Active: ");
  Serial.println(sortingRequest);

  Serial.println("LED OUTPUT:");

  Serial.print("Red: ");
  Serial.println(redState ? "ON" : "OFF");

  Serial.print("Green: ");
  Serial.println(greenState ? "ON" : "OFF");

  Serial.print("Blue: ");
  Serial.println(blueState ? "ON" : "OFF");

  Serial.println("=====================================");
}


// ==================================================
// LOAD CELL CALIBRATION STORAGE
// UNCHANGED
// ==================================================

void loadCalibration() {

  CalibrationData savedData = calibrationStorage.read();

  if (savedData.magic == calibrationMagic &&
      isfinite(savedData.factor) &&
      savedData.factor != 0) {

    calibrationFactor = savedData.factor;

    scale.set_scale(calibrationFactor);

    if (scale.wait_ready_timeout(1000)) {

      scale.tare();

      weightCalibrated = true;

      Serial.println("Saved calibration loaded.");

      Serial.print("Calibration factor: ");
      Serial.println(calibrationFactor);
    }

    else {

      weightCalibrated = false;

      Serial.println("Saved calibration found, but HX711 is unavailable.");
    }
  }

  else {

    weightCalibrated = false;

    Serial.println("No saved calibration found.");
  }
}


// ==================================================
// SERIAL INPUT FOR CALIBRATION
// UNCHANGED
// ==================================================

bool readSerialLine(char *input, int inputSize) {

  unsigned long startTime = millis();

  int position = 0;

  while (millis() - startTime < calibrationTimeout) {

    while (Serial.available()) {

      char character = Serial.read();

      if (character == 'X' || character == 'x') {
        return false;
      }

      if (character == 'W' || character == 'w') {

        if (position > 0) {

          input[position] = '\0';

          return true;
        }
      }

      else if (character == '\n' || character == '\r') {

        if (position > 0) {

          input[position] = '\0';

          return true;
        }
      }

      else if (position < inputSize - 1) {

        input[position] = character;
        position++;
      }
    }
  }

  input[position] = '\0';

  return false;
}


// ==================================================
// LOAD CELL CALIBRATION
// UNCHANGED
// ==================================================

void calibrateScale() {

  Serial.println();
  Serial.println("================================");
  Serial.println("STARTING LOAD CELL CALIBRATION");
  Serial.println("================================");

  Serial.println("Keep the load cell EMPTY.");
  Serial.println("Automatic tare starts in 2 seconds.");

  delay(2000);

  if (!scale.wait_ready_timeout(2000)) {

    Serial.println("HX711 is not responding.");
    Serial.println("Check DT, SCK, VCC and GND.");

    return;
  }

  scale.tare(10);

  delay(500);

  Serial.println("Empty scale tare completed.");

  Serial.println();
  Serial.println("Place a known weight on the load cell.");
  Serial.println("Enter its weight in grams.");
  Serial.println("Example: 500");
  Serial.println("Press ENTER or type W after the number.");
  Serial.println("Press X to cancel.");

  char input[20];

  if (!readSerialLine(input, sizeof(input))) {

    Serial.println("Calibration cancelled or timed out.");

    return;
  }

  char *endPointer;

  float knownWeight = strtof(input, &endPointer);

  if (endPointer == input ||
      *endPointer != '\0' ||
      !isfinite(knownWeight) ||
      knownWeight <= 0 ||
      knownWeight > maximumWeight) {

    Serial.println("Invalid calibration weight.");

    return;
  }

  Serial.print("Entered weight: ");
  Serial.print(knownWeight);
  Serial.println(" grams");

  Serial.println("Waiting for weight reading...");

  delay(1500);

  if (!scale.wait_ready_timeout(2000)) {

    Serial.println("HX711 is not responding.");

    return;
  }

  float measuredValue = scale.get_value(20);

  Serial.print("Raw measured value: ");
  Serial.println(measuredValue);

  if (!isfinite(measuredValue) ||
      fabs(measuredValue) < 1.0) {

    Serial.println("Calibration failed.");
    Serial.println("No valid weight change detected.");

    return;
  }

  calibrationFactor = measuredValue / knownWeight;

  if (!isfinite(calibrationFactor) ||
      calibrationFactor == 0) {

    Serial.println("Invalid calibration factor.");

    return;
  }

  Serial.print("Calculated calibration factor: ");
  Serial.println(calibrationFactor, 6);

  scale.set_scale(calibrationFactor);

  float verificationWeight = scale.get_units(10);

  Serial.print("Verification weight: ");
  Serial.print(verificationWeight);
  Serial.println(" grams");

  if (!isfinite(verificationWeight)) {

    Serial.println("Calibration verification failed.");

    return;
  }

  CalibrationData newData;

  newData.magic = calibrationMagic;
  newData.factor = calibrationFactor;

  calibrationStorage.write(newData);

  scale.tare(10);

  weightCalibrated = true;

  Serial.println();
  Serial.println("CALIBRATION COMPLETED SUCCESSFULLY.");

  Serial.print("Calibration status: ");
  Serial.println(weightCalibrated ? "TRUE" : "FALSE");

  Serial.println("Calibration saved permanently.");

  Serial.print("Calibration factor: ");
  Serial.println(calibrationFactor, 6);

  Serial.println("Load cell is ready.");
}


// ==================================================
// SENSOR READING
// ==================================================

void readSensors() {

  metalDetected = digitalRead(metalPin) == LOW;

  moistureRawValue = analogRead(moisturePin);

  moisturePercentage = map(
    moistureRawValue,
    dryValue,
    wetValue,
    0,
    100
  );

  moisturePercentage = constrain(
    moisturePercentage,
    0,
    100
  );

  hx711Ready = scale.wait_ready_timeout(100);

  if (!hx711Ready) {

    weightGrams = 0;

    return;
  }

  if (!weightCalibrated) {

    weightGrams = 0;

    return;
  }

  float measuredWeight = scale.get_units(3);

  if (!isfinite(measuredWeight) ||
      measuredWeight < -50 ||
      measuredWeight > maximumWeight) {

    weightGrams = 0;
  }

  else {

    if (measuredWeight < 0) {
      measuredWeight = 0;
    }

    weightGrams = (int) measuredWeight;
  }
}


// ==================================================
// DISPLAY SENSOR READINGS
// ==================================================

void displaySensorReadings() {

  Serial.println();
  Serial.println("========== ECOTRACE SENSOR READINGS ==========");

  Serial.println();
  Serial.println("METAL SENSOR:");

  Serial.println(metalDetected ? "Metal Detected" : "No Metal Detected");

  Serial.println();
  Serial.println("MOISTURE SENSOR:");

  Serial.print("Raw Value: ");
  Serial.println(moistureRawValue);

  Serial.print("Moisture Percentage: ");
  Serial.print(moisturePercentage);
  Serial.println("%");

  Serial.println();
  Serial.println("LOAD CELL (HX711):");

  if (!hx711Ready) {

    Serial.println("Status: Unavailable");
  }

  else if (!weightCalibrated) {

    Serial.println("Status: Not calibrated");
  }

  else {

    Serial.println("Status: Working");

    Serial.print("Weight: ");
    Serial.print(weightGrams);
    Serial.println(" grams");
  }

  Serial.println();
  Serial.println("SYSTEM STATUS:");

  Serial.print("Measurement: ");
  Serial.println(measuring ? "ACTIVE" : "INACTIVE");

  Serial.print("Sorting Request: ");
  Serial.println(sortingRequest ? "ACTIVE" : "INACTIVE");

  Serial.print("I2C Communication: ");
  Serial.println(i2cFault ? "ERROR" : "CONNECTED");

  Serial.println("=============================================");
}


// ==================================================
// BUTTON OPERATIONS
// ==================================================

void startMeasurement() {

  measuring = true;
  sortingRequest = false;

  commandReceived = false;
  sortingLedActive = false;

  sortingTimeoutFault = false;

  Serial.println("Measurement started.");
  Serial.println("BLUE LED ON.");
}


void requestSorting() {

  if (!measuring) {

    Serial.println("Press START before requesting sorting.");

    return;
  }

  measuring = false;

  sortingRequest = true;
  commandReceived = false;

  sortingRequestTime = millis();

  Serial.println("Sorting requested.");
  Serial.println("GREEN LED ON.");
  Serial.println("Waiting for Raspberry Pi decision.");
}


// ==================================================
// BUTTON DEBOUNCING
// ==================================================

void checkButtons() {

  // START BUTTON

  bool startReading = digitalRead(startButtonPin);

  if (startReading != lastStartReading) {

    lastStartDebounceTime = millis();

    lastStartReading = startReading;
  }

  if (millis() - lastStartDebounceTime >= debounceDelay) {

    if (startReading != stableStartButton) {

      stableStartButton = startReading;

      if (stableStartButton == LOW) {

        startMeasurement();
      }
    }
  }

  // SORTING BUTTON

  bool sortingReading = digitalRead(sortingButtonPin);

  if (sortingReading != lastSortingReading) {

    lastSortingDebounceTime = millis();

    lastSortingReading = sortingReading;
  }

  if (millis() - lastSortingDebounceTime >= debounceDelay) {

    if (sortingReading != stableSortingButton) {

      stableSortingButton = sortingReading;

      if (stableSortingButton == LOW) {

        requestSorting();
      }
    }
  }
}


// ==================================================
// I2C RECEIVE CALLBACK
// ==================================================

void receiveCommand(int numberOfBytes) {

  if (numberOfBytes != 3) {

    while (Wire.available()) {
      Wire.read();
    }

    return;
  }

  byte header = Wire.read();
  byte command = Wire.read();
  byte confirmation = Wire.read();

  if (header != 0xBB ||
      command != confirmation ||
      command > 3) {

    return;
  }

  receivedCommand = command;
  commandReceived = true;
}


// ==================================================
// I2C SEND CALLBACK
// ==================================================

void sendStatus() {

  lastI2CRequest = millis();

  statusPacket[0] = 0xAA;

  statusPacket[1] = metalDetected;

  statusPacket[2] = highByte(weightGrams);
  statusPacket[3] = lowByte(weightGrams);

  statusPacket[4] = highByte(moisturePercentage);
  statusPacket[5] = lowByte(moisturePercentage);

  byte flags = 0;

  if (measuring) flags |= 1;
  if (sortingRequest) flags |= 128;

  statusPacket[6] = flags;

  statusPacket[7] = 0;

  byte checksum = 0;

  for (int i = 1; i <= 7; i++) {
    checksum += statusPacket[i];
  }

  statusPacket[8] = checksum;

  Wire.write(statusPacket, 9);
}


// ==================================================
// SERVO OPERATIONS
// ==================================================

void openRecyclable() {

  // Open recyclable servo.
  // Keep rejected servo closed.

  recyclableServo.write(recyclableOpenAngle);
  rejectedServo.write(rejectedClosedAngle);

  servoMoving = true;

  servoStartTime = millis();

  Serial.println("Recyclable servo opened.");
  Serial.print("Recyclable servo angle: ");
  Serial.println(recyclableOpenAngle);
}


void openRejected() {

  // Open rejected servo.
  // Keep recyclable servo closed.

  recyclableServo.write(recyclableClosedAngle);
  rejectedServo.write(rejectedOpenAngle);

  servoMoving = true;

  servoStartTime = millis();

  Serial.println("Rejected servo opened.");
  Serial.print("Rejected servo angle: ");
  Serial.println(rejectedOpenAngle);
}


void closeBothServos() {

  recyclableServo.write(recyclableClosedAngle);
  rejectedServo.write(rejectedClosedAngle);

  servoMoving = false;

  Serial.println("Both servos closed.");
}


// ==================================================
// PROCESS RASPBERRY PI COMMAND
// ==================================================

void processCommand() {

  if (!sortingRequest || !commandReceived) {
    return;
  }

  sortingTimeoutFault = false;

  if (receivedCommand == 1) {

    Serial.println("Recyclable waste detected.");

    openRecyclable();
  }

  else if (receivedCommand == 2) {

    Serial.println("Organic waste detected.");

    closeBothServos();
  }

  else if (receivedCommand == 3) {

    Serial.println("Rejected waste detected.");

    openRejected();
  }

  else {

    Serial.println("HOLD command received.");

    closeBothServos();
  }

  // Green LED remains ON for 1.2 seconds
  // for every sorting decision.

  sortingLedActive = true;
  sortingLedStartTime = millis();

  sortingRequest = false;
  commandReceived = false;
}


// ==================================================
// AUTOMATIC SERVO CLOSING
// ==================================================

void updateServo() {

  if (servoMoving &&
      millis() - servoStartTime >= servoTime) {

    closeBothServos();

    Serial.println("Servo returned to closed position.");
  }
}


// ==================================================
// COMMUNICATION TIMEOUT
// ==================================================

void checkCommunication() {

  if (millis() - lastI2CRequest > i2cTimeout) {

    i2cFault = true;
  }

  else {

    i2cFault = false;
  }

  if (sortingRequest &&
      millis() - sortingRequestTime >= sortingTimeout) {

    sortingTimeoutFault = true;
  }
}


// ==================================================
// SERIAL CALIBRATION COMMAND
// ==================================================

void checkSerial() {

  if (Serial.available()) {

    char input = Serial.read();

    if (input == 'C' || input == 'c') {

      if (servoMoving) {

        Serial.println("Cannot calibrate while servo is moving.");

        return;
      }

      measuring = false;
      sortingRequest = false;
      commandReceived = false;
      sortingLedActive = false;

      closeBothServos();

      calibrateScale();
    }
  }
}


// ==================================================
// SETUP
// ==================================================

void setup() {

  Serial.begin(9600);

  pinMode(metalPin, INPUT_PULLUP);

  pinMode(startButtonPin, INPUT_PULLUP);
  pinMode(sortingButtonPin, INPUT_PULLUP);

  pinMode(redPin, OUTPUT);
  pinMode(greenPin, OUTPUT);
  pinMode(bluePin, OUTPUT);

  // All LEDs OFF at startup.
  // Common-anode RGB LED.

  digitalWrite(redPin, HIGH);
  digitalWrite(greenPin, HIGH);
  digitalWrite(bluePin, HIGH);

  recyclableServo.attach(recyclableServoPin);
  rejectedServo.attach(rejectedServoPin);

  closeBothServos();

  delay(500);

  scale.begin(hx711DT, hx711SCK);

  Wire.begin(arduinoAddress);

  Wire.onReceive(receiveCommand);
  Wire.onRequest(sendStatus);

  lastI2CRequest = millis();

  Serial.println();
  Serial.println("================================");
  Serial.println("ECOTRACE ARDUINO STARTED");
  Serial.println("================================");

  Serial.println("Type C to calibrate the load cell.");

  if (scale.wait_ready_timeout(1000)) {

    loadCalibration();
  }

  else {

    weightCalibrated = false;

    Serial.println("HX711 unavailable. Load cell reading disabled.");
  }

  updateLED();

  reportErrors();
}


// ==================================================
// MAIN LOOP
// ==================================================

void loop() {

  checkButtons();

  if (millis() - lastSensorRead >= sensorInterval) {

    lastSensorRead = millis();

    readSensors();
  }

  if (millis() - lastDisplayTime >= displayInterval) {

    lastDisplayTime = millis();

    displaySensorReadings();
  }

  processCommand();

  updateServo();

  checkCommunication();

  checkSerial();

  updateLED();

  displayLEDStatus();

  reportErrors();
}
