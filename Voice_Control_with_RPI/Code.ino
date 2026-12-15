#include <ArduinoBLE.h>   
#include <Wire.h>         
#include <BH1750.h>       

// Output pins
const int bathroom = 2;   
const int hall = 3;   
const int fan  = 4;   

const float threshold = 80.0;

BH1750 lightMeter;

// A BLE "service" groups related data. UUIDs identify things uniquely,
// and the Pi must use the same ones to find them.
BLEService voiceService("19B10000-E8F2-537E-4F6C-D104768A1214");

// BLERead and BLEWrite allows the Pi to read and write it.
BLEStringCharacteristic commandChar("19B10001-E8F2-537E-4F6C-D104768A1214", BLERead | BLEWrite, 20);

//functions
void setupOutputs();
void setupLightSensor();
void setupBLE();
void checkForCommand();
void handleCommand(String cmd);
float readLux();
bool isDark(float lux);
void lightIfDark(int pin, bool dark, const char* room);
void allOff();

void setup() {
  Serial.begin(9600);   

  setupOutputs();
  setupLightSensor();
  setupBLE();
}

void loop() {
  // Receives incoming Bluetooth events.
  BLE.poll();

  checkForCommand();
}

void setupOutputs() {
  pinMode(bathroom, OUTPUT);
  pinMode(hall, OUTPUT);
  pinMode(fan, OUTPUT);
}
// Starts the I2C bus and the BH1750 light sensor.
void setupLightSensor() {
  Wire.begin();                       
  if (!lightMeter.begin()) {          
    Serial.println("BH1750 not found");
  }
}
// Starts Bluetooth and advertises the service so the Pi can find it.
void setupBLE() {
  if (!BLE.begin()) {                
    Serial.println("BLE failed to start");
    while (1);                       
  }
  // Set up what the Arduino shows, so the Pi can find it by name.
  BLE.setLocalName("VoiceLights");
  BLE.setAdvertisedService(voiceService);
  voiceService.addCharacteristic(commandChar);
  BLE.addService(voiceService);
  // start broadcasting 
  BLE.advertise();                   
  Serial.println("Advertising as VoiceLights...");
}
// Checks whether the Pi wrote a new command, then passes it on.
void checkForCommand() {

  if (commandChar.written()) {
    String cmd = commandChar.value();
    cmd.trim();                     
    cmd.toUpperCase();               
    Serial.print("Received: ");
    Serial.println(cmd);
    handleCommand(cmd);
  }
}
// Decides what to switch based on the command and the light level.
void handleCommand(String cmd) {
  float lux = readLux();
  bool dark = isDark(lux);
  if (cmd == "BATHROOM") {
    // Light only turns on if the room is dark.
    lightIfDark(bathroom, dark, "Bathroom");
  }
  else if (cmd == "HALLWAY") {
    lightIfDark(hall, dark, "Hallway");
  }
  else if (cmd == "FAN") {
    // An exhaust fan doesn't depend on room brightness, so no light check.
    digitalWrite(fan, HIGH);
  }
  else if (cmd == "OFF") {
    // Reset everything.
    allOff();
  }
}

// Reads the sensor and prints the value.
float readLux() {
  float lux = lightMeter.readLightLevel();
  Serial.print("Lux: ");
  Serial.println(lux);
  return lux;
}
// True when the reading is below the threshold.
bool isDark(float lux) {
  return (lux < threshold);
}
// Switches a light on only if the room is dark, otherwise leaves it off.
void lightIfDark(int pin, bool dark, const char* room) {
  if (dark) digitalWrite(pin, HIGH);
  else {
    Serial.print(room);
    Serial.println(" already bright, light stays off");
  }
}
// Switches all three outputs off.
void allOff() {
  digitalWrite(bathroom, LOW);
  digitalWrite(hall, LOW);
  digitalWrite(fan, LOW);
}
