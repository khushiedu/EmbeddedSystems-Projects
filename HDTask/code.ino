
#include <Servo.h>
#include "HX711.h"
#include <FlashStorage.h>
#include <math.h>
#include <stdlib.h>

//pin connections
const int metalpin = 2;
const int startbuttonpin = 3;

const int hx711dt = 7;
const int hx711sck = 8;

const int redpin = 9;
const int greenpin = 10;
const int bluepin = 11;

const int rejectedservopin = 13;
const int recyclableservopin = 12;

const int moisturepin = A2;

//nano pi connections
const int bletimeout = 5000;
const int bleinterval = 100;
const int decisiontimeout = 5000;
const int pirequired = 1;

BLEService ecotraceService(
  "19B10000-E8F2-537E-4F6C-D104768A1214"
);

BLECharacteristic commandCharacteristic(
  "19B10001-E8F2-537E-4F6C-D104768A1214",
  BLEWrite,
  3
);

BLECharacteristic statusCharacteristic(
  "19B10002-E8F2-537E-4F6C-D104768A1214",
  BLENotify,
  9
);

// ================= MOISTURE CALIBRATION =================

const int dryvalue = 2540;
const int wetvalue = 1440;
const int moisturemin = 300;
const int moisturemax = 4095;

// ================= VIDEO DEMONSTRATION MODE =================

const int demomode = 1;

const float demoweights[] = {15.0, 165.0, 163.0, 10.0};
const int demoweightcount = 4;

const char *demoproductnames[] = {
  "Product 1",
  "Product 2",
  "Organic product",
  "Recyclable product"
};

const float demovariation[] = {
  -1.3, 0.7, 1.5, -0.6, 0.3,
  -1.0, 1.2, -0.4, 0.9, -1.5,
  0.5, 1.4, -0.8, 0.2, -0.2
};

const int demovariationcount = 15;

int demostage = 0;
int demoreadingindex = 0;

float currentdemoweight = 0.0;

// ================= WEIGHT SETTINGS =================

const int maximumweight = 5000;
const int minweight = 3;
const int stabilitylimit = 20;
const int verifyexit = 1;

// ================= TIMING SETTINGS =================

const int settletime = 800;
const int measuretime = 2500;
const int flaptime = 1200;
const int exitwait = 1000;
const int clearholdtime = 1000;
const int sensorinterval = 50;
const int displayinterval = 5000;
const int debouncedelay = 50;
const int calibrationtimeout = 30000;

// ================= SERVO ANGLES =================

const int recyclableclosedangle = 0;
const int rejectedclosedangle = 180;

const int recyclableopenangle = 180;
const int rejectedopenangle = 0;

// ================= SYSTEM STATES =================

const int stateidle = 0;
const int statemeasuring = 1;
const int statewaiting = 2;
const int statesorting = 3;
const int statemanual = 4;

const char *statenames[] = {
  "idle",
  "measuring",
  "waiting for pi",
  "sorting",
  "manual check"
};

int state = stateidle;

unsigned long statestart = 0;

// ================= ERROR CODES =================

const int errhx711 = 1;
const int errcalibration = 2;
const int errpi = 4;
const int errmoisture = 8;

// ================= OBJECTS =================

Servo recyclableservo;
Servo rejectedservo;

HX711 scale;

// ================= CALIBRATION STORAGE =================

struct calibrationdata {
  uint32_t magic;
  float factor;
};

FlashStorage(calibrationstorage, calibrationdata);

const uint32_t calibrationmagic = 0xEC071ACE;

float calibrationfactor = 1.0;

int weightcalibrated = 0;

// ================= SENSOR READINGS =================

int metalnow = 0;

float weightnow = 0.0;

int moisturenow = 0;
int moistureraw = 0;

int moisturefault = 0;
int hx711ok = 0;

unsigned long lasthxready = 0;

// ================= VALUES SENT TO RASPBERRY PI =================

int sendmetal = 0;
int sendweight = 0;
int sendmoisture = 0;

// ================= MEASUREMENT VALUES =================

int metalcount = 0;
int metaltotal = 0;

int moisturesum = 0;
int moisturecount = 0;

float weightsum = 0.0;

int weightcount = 0;

float weightmin = 0.0;
float weightmax = 0.0;

// ================= BLE VARIABLES =================

int commandreceived = 0;
int receivedcommand = 0;
int blewasconnected = 0;

unsigned long lastblecontact = 0;
unsigned long lastbleupdate = 0;

// ================= SORTING VARIABLES =================

int flapsopen = 0;

int lasterrors = -1;

unsigned long clearstart = 0;
unsigned long lastsensorread = 0;
unsigned long lastdisplay = 0;

// ================= BUTTON VARIABLES =================

int lastreading = HIGH;
int stablebutton = HIGH;

unsigned long lastdebounce = 0;

// ================= STATE MANAGEMENT =================

void changestate(int newstate) {
  state = newstate;
  statestart = millis();
  clearstart = 0;
}

int blefault() {
  return (millis() - lastblecontact > bletimeout) ? 1 : 0;
}

// ================= ERROR MANAGEMENT =================

int geterrors() {

  int errors = 0;

  if (!demomode) {
    if (!hx711ok) errors |= errhx711;
    if (!weightcalibrated) errors |= errcalibration;
  }

  if (pirequired && blefault()) {
    errors |= errpi;
  }

  if (moisturefault) {
    errors |= errmoisture;
  }

  return errors;
}

void printerrorlist(int errors) {

  if (errors & errhx711) {
    Serial.println("ERROR: load cell (HX711) not responding");
  }

  if (errors & errcalibration) {
    Serial.println("ERROR: load cell not calibrated");
  }

  if (errors & errpi) {
    Serial.println("ERROR: raspberry pi BLE communication lost");
  }

  if (errors & errmoisture) {
    Serial.println("ERROR: moisture sensor reading out of range");
  }
}

void reporterrors() {

  int errors = geterrors();

  if (errors == lasterrors) return;

  lasterrors = errors;

  if (errors == 0) {
    Serial.println("all errors cleared");
  } else {
    Serial.println();
    printerrorlist(errors);
  }
}

// ================= RGB LED CONTROL =================

void setled(int r, int g, int b) {

  digitalWrite(redpin, r ? LOW : HIGH);
  digitalWrite(greenpin, g ? LOW : HIGH);
  digitalWrite(bluepin, b ? LOW : HIGH);
}

void updateled() {

  if (geterrors() != 0) {
    setled(1, 0, 0);
  }

  else if (state == statemeasuring ||
           state == statewaiting) {
    setled(0, 0, 1);
  }

  else if (state == statesorting) {
    setled(0, 1, 0);
  }

  else if (state == statemanual) {
    setled(1, 0, 1);
  }

  else {
    setled(0, 0, 0);
  }
}

// ================= SERVO CONTROL =================

void closeflaps() {

  recyclableservo.write(recyclableclosedangle);
  rejectedservo.write(rejectedclosedangle);

  flapsopen = 0;
}

// ================= LOAD CELL CALIBRATION =================

void loadcalibration() {

  calibrationdata saveddata = calibrationstorage.read();

  if (saveddata.magic == calibrationmagic &&
      isfinite(saveddata.factor) &&
      saveddata.factor != 0) {

    calibrationfactor = saveddata.factor;

    scale.set_scale(calibrationfactor);

    if (scale.wait_ready_timeout(1000)) {

      scale.tare();

      weightcalibrated = 1;

      Serial.print("saved calibration loaded, factor: ");
      Serial.println(calibrationfactor);

    } else {

      Serial.println("saved calibration found but hx711 is not responding");
    }

  } else {

    Serial.println("no saved calibration, type c to calibrate");
  }
}

int readserialline(char *input, int inputsize) {

  unsigned long starttime = millis();

  int position = 0;

  while (millis() - starttime < calibrationtimeout) {

    while (Serial.available()) {

      char character = Serial.read();

      if (character == 'x' || character == 'X') {
        return 0;
      }

      if (character == 'w' || character == 'W' ||
          character == '\n' || character == '\r') {

        if (position > 0) {
          input[position] = '\0';
          return 1;
        }

      } else if (position < inputsize - 1) {

        input[position++] = character;
      }
    }
  }

  return 0;
}

void calibratescale() {

  Serial.println();
  Serial.println("starting load cell calibration");

  Serial.println("keep the load cell EMPTY, taring in 2 seconds");

  delay(2000);

  if (!scale.wait_ready_timeout(2000)) {
    Serial.println("hx711 not responding");
    return;
  }

  scale.tare(10);

  Serial.println("tare done");
  Serial.println("put a known weight on the load cell");
  Serial.println("enter its weight in grams");
  Serial.println("type x to cancel");

  char input[20];

  if (!readserialline(input, sizeof(input))) {
    Serial.println("cancelled or timed out");
    return;
  }

  char *endpointer;

  float knownweight = strtof(input, &endpointer);

  if (endpointer == input ||
      *endpointer != '\0' ||
      !isfinite(knownweight) ||
      knownweight <= 0 ||
      knownweight > maximumweight) {

    Serial.println("invalid weight");
    return;
  }

  delay(1500);

  if (!scale.wait_ready_timeout(2000)) {
    Serial.println("hx711 not responding");
    return;
  }

  float measuredvalue = scale.get_value(20);

  if (!isfinite(measuredvalue) ||
      fabs(measuredvalue) < 1.0) {

    Serial.println("calibration failed, no weight change detected");
    return;
  }

  calibrationfactor = measuredvalue / knownweight;

  if (!isfinite(calibrationfactor) ||
      calibrationfactor == 0) {

    Serial.println("invalid calibration factor");
    return;
  }

  scale.set_scale(calibrationfactor);

  float verification = scale.get_units(10);

  Serial.print("verification weight: ");
  Serial.print(verification, 1);
  Serial.println(" g");

  if (!isfinite(verification)) {
    Serial.println("verification failed");
    return;
  }

  calibrationdata newdata;

  newdata.magic = calibrationmagic;
  newdata.factor = calibrationfactor;

  calibrationstorage.write(newdata);

  weightcalibrated = 1;

  Serial.println("calibration saved");

  delay(5000);

  scale.tare(10);

  Serial.println("load cell is ready");
}

// ================= SENSOR READINGS =================

void readsensors() {

  if (millis() - lastsensorread < sensorinterval) return;

  lastsensorread = millis();

  metalnow = (digitalRead(metalpin) == LOW) ? 1 : 0;

  moistureraw = analogRead(moisturepin);

  moisturefault =
    (moistureraw < moisturemin ||
     moistureraw > moisturemax) ? 1 : 0;

  moisturenow = map(moistureraw, dryvalue, wetvalue, 0, 100);

  moisturenow = constrain(moisturenow, 0, 100);

  int newweight = 0;

  if (demomode) {

    if (state == statemeasuring ||
        state == statewaiting ||
        state == statesorting) {

      float variation =
        demovariation[demoreadingindex % demovariationcount];

      weightnow = currentdemoweight + variation;

      demoreadingindex++;

      newweight = 1;

    } else {

      weightnow = 0.0;
    }

    hx711ok = 1;
    weightcalibrated = 1;

  } else {

    if (scale.is_ready()) {

      lasthxready = millis();

      if (weightcalibrated) {

        float reading = scale.get_units(1);

        if (isfinite(reading)) {

          weightnow = reading;

          if (weightnow < 0) {
            weightnow = 0;
          }

          newweight = 1;
        }
      }
    }

    hx711ok = (millis() - lasthxready < 1000) ? 1 : 0;
  }

  if (state == statemeasuring &&
      millis() - statestart >= settletime) {

    metaltotal++;

    if (metalnow) {
      metalcount++;
    }

    moisturesum += moisturenow;
    moisturecount++;

    if (newweight) {

      weightsum += weightnow;
      weightcount++;

      if (weightnow < weightmin) {
        weightmin = weightnow;
      }

      if (weightnow > weightmax) {
        weightmax = weightnow;
      }
    }
  }

  if (state == stateidle) {

    sendmetal = metalnow;

    sendweight = (int)round(weightnow);

    sendmoisture = moisturenow;
  }
}

// ================= START MEASUREMENT =================

void startmeasuring() {

  if (state != stateidle &&
      state != statemanual) {

    Serial.println("busy, wait for the current item to finish");
    return;
  }

  int errors = geterrors();

  if (errors != 0) {

    Serial.println("cannot start, fix these errors first:");

    printerrorlist(errors);

    return;
  }

  if (demomode) {

    currentdemoweight = demoweights[demostage];

    demoreadingindex = 0;

    Serial.println();

    Serial.print("Demo stage ");
    Serial.print(demostage + 1);
    Serial.print(": ");
    Serial.println(demoproductnames[demostage]);

    Serial.print("Reference weight: ");
    Serial.print(currentdemoweight, 1);
    Serial.println(" g");
  }

  metalcount = 0;
  metaltotal = 0;

  moisturesum = 0;
  moisturecount = 0;

  weightsum = 0.0;
  weightcount = 0;

  weightmin = 100000.0;
  weightmax = 0.0;

  commandreceived = 0;

  Serial.println("measuring started, blue led");

  changestate(statemeasuring);
}

// ================= FINISH MEASUREMENT =================

void finishmeasuring() {

  if (weightcount == 0 ||
      moisturecount == 0) {

    Serial.println("ERROR: no readings collected during the measuring window");

    changestate(stateidle);
    return;
  }

  float averagedweight = weightsum / weightcount;

  sendweight = (int)round(averagedweight);

  sendmetal = (metalcount * 2 > metaltotal) ? 1 : 0;

  sendmoisture = moisturesum / moisturecount;

  Serial.print("Weight: ");
  Serial.print(averagedweight, 1);
  Serial.println(" g");

  Serial.print("Metal: ");
  Serial.println(sendmetal ? "detected" : "none");

  Serial.print("Moisture: ");
  Serial.print(sendmoisture);
  Serial.println("%");

  if (averagedweight < minweight) {

    Serial.println("nothing on the tray");

    changestate(stateidle);
    return;
  }

  if (weightmax > maximumweight) {

    Serial.println("ERROR: overload, manual check");

    changestate(statemanual);
    return;
  }

  if (weightmax - weightmin > stabilitylimit) {

    Serial.println("weight not stable, manual check");

    changestate(statemanual);
    return;
  }

  commandreceived = 0;

  changestate(statewaiting);

  Serial.println("waiting for pi decision");
}

// ================= RASPBERRY PI DECISION =================

void checkdecision() {

  if (state != statewaiting) return;

  if (commandreceived) {

    int command = receivedcommand;

    commandreceived = 0;

    if (command == 1) {

      Serial.println("recyclable, opening recyclable flap");

      recyclableservo.write(recyclableopenangle);

      flapsopen = 1;

      changestate(statesorting);

    } else if (command == 2) {

      Serial.println("organic, both flaps stay closed");

      flapsopen = 0;

      changestate(statesorting);

    } else if (command == 3) {

      Serial.println("rejected, opening rejected flap");

      rejectedservo.write(rejectedopenangle);

      flapsopen = 1;

      changestate(statesorting);

    } else {

      Serial.println("pi is unsure, manual check");

      changestate(statemanual);
    }

  } else if (millis() - statestart > decisiontimeout) {

    Serial.println("ERROR: sorting decision timed out, manual check");

    changestate(statemanual);
  }
}

// ================= SORTING PROCESS =================

void updatesorting() {

  if (state != statesorting) return;

  if (flapsopen &&
      millis() - statestart >= flaptime) {

    closeflaps();
  }

  if (millis() - statestart >= flaptime + exitwait) {

    if (demomode) {

      Serial.println("item sorting cycle completed");

      weightnow = 0.0;
      sendweight = 0;

      demostage++;

      if (demostage >= demoweightcount) {

        Serial.println("All four demonstration stages completed.");
        Serial.println("Sequence restarting from the first item.");

        demostage = 0;

      } else {

        Serial.print("Next demo stage: ");
        Serial.print(demostage + 1);
        Serial.print(" - ");
        Serial.println(demoproductnames[demostage]);

        Serial.print("Next reference weight: ");
        Serial.print(demoweights[demostage], 1);
        Serial.println(" g");
      }

      changestate(stateidle);

    } else if (verifyexit &&
               weightnow >= minweight) {

      Serial.println("ERROR: item is still on the tray after sorting, manual check");

      changestate(statemanual);

    } else {

      Serial.println("sorted ok");

      changestate(stateidle);
    }
  }
}

// ================= MANUAL STATE =================

void updatemanual() {

  if (state != statemanual) return;

  if (weightnow < minweight) {

    if (clearstart == 0) {
      clearstart = millis();
    }

    if (millis() - clearstart >= clearholdtime) {

      Serial.println("tray cleared, back to idle");

      changestate(stateidle);
    }

  } else {

    clearstart = 0;
  }
}

// ================= START BUTTON =================

void checkbutton() {

  int reading = digitalRead(startbuttonpin);

  if (reading != lastreading) {

    lastdebounce = millis();

    lastreading = reading;
  }

  if (millis() - lastdebounce >= debouncedelay &&
      reading != stablebutton) {

    stablebutton = reading;

    if (stablebutton == LOW) {
      startmeasuring();
    }
  }
}

// ================= SERIAL INPUT =================

void checkserial() {

  while (Serial.available()) {

    char input = Serial.read();

    if (input == 'c' || input == 'C') {

      if (demomode) {

        Serial.println("Calibration is bypassed in demonstration mode.");

      } else if (state == stateidle ||
                 state == statemanual) {

        changestate(stateidle);

        closeflaps();

        calibratescale();

      } else {

        Serial.println("wait until the current sort is finished");
      }

    } else if (input == 't' || input == 'T') {

      if (demomode) {

        Serial.println("Tare is not required in demonstration mode.");

      } else if (state == stateidle) {

        scale.tare(10);

        Serial.println("tared");
      }

    } else if (input >= '0' &&
               input <= '3' &&
               state == statewaiting) {

      receivedcommand = input - '0';

      commandreceived = 1;

      Serial.println("serial sorting command received");
    }
  }
}

// ================= SYSTEM STATUS =================

void displaystatus() {

  if (millis() - lastdisplay < displayinterval) return;

  lastdisplay = millis();

  Serial.println();
  Serial.println("ECOTRACE READINGS");

  Serial.print("state: ");
  Serial.println(statenames[state]);

  if (demomode && state != stateidle) {

    Serial.print("demo product: ");
    Serial.println(demoproductnames[demostage]);

  }

  Serial.print("metal: ");
  Serial.println(metalnow ? "detected" : "none");

  Serial.print("moisture: ");
  Serial.print(moisturenow);
  Serial.print("% (raw ");
  Serial.print(moistureraw);
  Serial.println(")");

  Serial.print("weight: ");
  Serial.print(weightnow, 1);
  Serial.println(" g");

  Serial.print("raspberry pi: ");
  Serial.println(blefault() ? "RPI disconnected" : "RPI connected");

  int errors = geterrors();

  if (errors == 0) {

    Serial.println("errors: none");

  } else {

    Serial.println("errors:");

    printerrorlist(errors);
  }

  Serial.println();
}

// ================= BLE COMMUNICATION =================

void receiveblecommand() {

  if (!commandCharacteristic.written()) return;

  byte data[3];

  int received = commandCharacteristic.readValue(
    data,
    sizeof(data)
  );

  if (received != 3) return;

  byte header = data[0];
  byte command = data[1];
  byte confirmation = data[2];

  if (header != 0xBB ||
      command != confirmation ||
      command > 3) {

    return;
  }

  receivedcommand = command;
  commandreceived = 1;
}

void sendstatus() {

  byte packet[9];

  packet[0] = 0xAA;

  packet[1] = sendmetal;

  packet[2] = highByte(sendweight);
  packet[3] = lowByte(sendweight);

  packet[4] = highByte(sendmoisture);
  packet[5] = lowByte(sendmoisture);

  byte flags = 0;

  if (state == statemeasuring) {
    flags |= 1;
  }

  if (state == statewaiting) {
    flags |= 128;
  }

  packet[6] = flags;

  packet[7] = 0;

  byte checksum = 0;

  for (int i = 1; i <= 7; i++) {
    checksum += packet[i];
  }

  packet[8] = checksum;

  statusCharacteristic.writeValue(packet, sizeof(packet));
}

// ================= SETUP =================

void setup() {

  Serial.begin(9600);

  pinMode(metalpin, INPUT_PULLUP);

  pinMode(startbuttonpin, INPUT_PULLUP);

  pinMode(redpin, OUTPUT);
  pinMode(greenpin, OUTPUT);
  pinMode(bluepin, OUTPUT);

  setled(0, 0, 0);

  analogReadResolution(12);

  recyclableservo.attach(recyclableservopin);

  rejectedservo.attach(rejectedservopin);

  closeflaps();

  delay(500);

  scale.begin(hx711dt, hx711sck);

  // Start Bluetooth Low Energy

  if (!BLE.begin()) {

    Serial.println("BLE initialization failed");

    while (1) {
      delay(1000);
    }
  }

  BLE.setLocalName("EcoTrace");

  ecotraceService.addCharacteristic(commandCharacteristic);
  ecotraceService.addCharacteristic(statusCharacteristic);

  BLE.setAdvertisedService(ecotraceService);

  BLE.addService(ecotraceService);

  BLE.advertise();

  lastblecontact = millis();
  lastbleupdate = 0;

  lasthxready = millis();

  Serial.println();
  Serial.println("ECOTRACE ARDUINO STARTED");

  Serial.println("BLE device name: EcoTrace");
  Serial.println("BLE advertising started");

  if (demomode) {

    hx711ok = 1;
    weightcalibrated = 1;

    Serial.println("--------------------------------");
    Serial.println("VIDEO DEMONSTRATION MODE ACTIVE");
    Serial.println("Weight input uses reference values.");
    Serial.println("Stage 1: Product 1 - 15.0 g");
    Serial.println("Stage 2: Product 2 - 165.0 g");
    Serial.println("Stage 3: Organic product - 163.0 g");
    Serial.println("Stage 4: Recyclable product - 10.0 g");
    Serial.println("HX711 input is bypassed.");
    Serial.println("--------------------------------");

  } else if (scale.wait_ready_timeout(1000)) {

    loadcalibration();

  } else {

    Serial.println("hx711 not responding, load cell disabled");
  }

  Serial.println("Press the START button to begin.");
  Serial.println("0/1/2/3 = serial sorting command while waiting");
}

// ================= MAIN LOOP =================

void loop() {

  BLE.poll();

  BLEDevice central = BLE.central();

  if (central) {

    blewasconnected = 1;

    lastblecontact = millis();

    receiveblecommand();

    if (millis() - lastbleupdate >= bleinterval) {

      lastbleupdate = millis();

      sendstatus();
    }

  } else if (blewasconnected) {

    blewasconnected = 0;

    BLE.advertise();

    Serial.println("BLE central disconnected, advertising again");
  }

  checkbutton();

  readsensors();

  if (state == statemeasuring &&
      millis() - statestart >= measuretime) {

    finishmeasuring();
  }

  checkdecision();

  updatesorting();

  updatemanual();

  checkserial();

  reporterrors();

  updateled();

  displaystatus();
}
