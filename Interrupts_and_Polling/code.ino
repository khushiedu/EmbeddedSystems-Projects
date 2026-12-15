#include <Wire.h>
#include <BH1750.h>

// Pin numbers
int pirPin = 2;
int buttonPin = 3;
int led1 = 6;
int led2 = 7;

BH1750 lightMeter;

// Flags set by interrupts, checked in loop
bool motion = false;
bool buttonPress = false;

// For button debounce
long lastPress = 0;

bool lightsOn = false;

void setup() {
  Serial.begin(9600);
  while (!Serial) {
  }

  pinMode(pirPin, INPUT);
  pinMode(buttonPin, INPUT_PULLUP);
  pinMode(led1, OUTPUT);
  pinMode(led2, OUTPUT);

  Wire.begin();
  lightMeter.begin();

  // Attach interrupts to PIR and button
  attachInterrupt(digitalPinToInterrupt(pirPin), motionISR, RISING);
  attachInterrupt(digitalPinToInterrupt(buttonPin), buttonISR, FALLING);

  Serial.println("System ready");
}

void loop() {
  // If motion was detected, check the light level
  if (motion == true) {
    motion = false;
    checkLight();
  }

  // If button was pressed, toggle the lights
  if (buttonPress == true) {
    buttonPress = false;
    if (lightsOn == true) {
      lightsOn = false;
    } else {
      lightsOn = true;
    }
    setLights();
    Serial.println("Button pressed, lights toggled");
  }
}

// Runs when PIR sensor detects motion
void motionISR() {
  motion = true;
}

// Runs when button is pressed
void buttonISR() {
  if (millis() - lastPress > 200) {
    buttonPress = true;
    lastPress = millis();
  }
}

// Reads light level and turns lights on if dark
void checkLight() {
  int lux = lightMeter.readLightLevel();
  Serial.print("Motion detected. Light level: ");
  Serial.println(lux);

  if (lux < 60) {
    lightsOn = true;
    setLights();
    Serial.println("It is dark, lights turned on");
  } else {
    Serial.println("It is bright, lights stay off");
  }
}

// Turns both LEDs on or off based on lightsOn
void setLights() {
  if (lightsOn == true) {
    digitalWrite(led1, HIGH);
    digitalWrite(led2, HIGH);
  } else {
    digitalWrite(led1, LOW);
    digitalWrite(led2, LOW);
  }
}
