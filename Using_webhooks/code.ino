
// Task 2.1P

// Include the libraries
#include <WiFiNINA.h>
#include "secrets.h"
#include "ThingSpeak.h"
#include "DHT.h"
#include <Wire.h>
#include <BH1750.h>

// WiFi and ThingSpeak details
char ssid[] = "S20FE";
char pass[] = "khushi2006";
unsigned long channelID = 3459630;
const char *apiKey = "5YMS6VSP94AGN9TF";

// WiFi client for the ThingSpeak connection
WiFiClient client;

// Set up the DHT22 temperature sensor on pin 2
#define DHTPIN 2
#define DHTTYPE DHT22
DHT dht(DHTPIN, DHTTYPE);

// Light sensor object
BH1750 lightMeter;

// Store the time of the last upload
unsigned long lastSend = 0;

// Send sensor data every 30 seconds
const unsigned long interval = 30000;

void setup() {
  // Start serial communication so sensor information can be viewed
  Serial.begin(9600);

  dht.begin();

  // Start I2C communication for the light sensor
  Wire.begin();
  lightMeter.begin();

  connectWiFi();

  ThingSpeak.begin(client);
}

void loop() {
  // Only take readings and upload them after 30 seconds
  if (millis() - lastSend >= interval) {
    float temp = getTemp();
    float lux = getLight();

    // Display the sensor readings in the Serial Monitor
    Serial.print("Temp: ");
    Serial.print(temp);
    Serial.print(" C, Light: ");
    Serial.print(lux);
    Serial.println(" lx");

    upload(temp, lux);

    lastSend = millis();
  }
}

// This function connects the Arduino to the WiFi network
void connectWiFi() {
  // Check if the WiFi module is available
  if (WiFi.status() == WL_NO_MODULE) {
    Serial.println("no wifi module");
    while (true);
  }

  // Print the WiFi firmware version
  Serial.println(WiFi.firmwareVersion());

  Serial.print("connecting to ");
  Serial.println(ssid);

  int tries = 0;

  // Try to connect to WiFi a maximum of 10 times
  while (WiFi.status() != WL_CONNECTED && tries < 10) {
    int status = WiFi.begin(ssid, pass);

    Serial.print("status: ");
    Serial.println(status);
    delay(5000);
    tries++;
  }

  // Print whether the connection was successful
  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("Connected");
  } else {
    Serial.println("Connection failed");
  }
}

// This function reads the temperature from the DHT22 sensor
float getTemp() {
  float t = dht.readTemperature();

  if (isnan(t)) {
    Serial.println("DHT read failed");
    return -1000;
  }

  return t;
}

// This function reads the light level in lux
float getLight() {
  return lightMeter.readLightLevel();
}

// This function sends the sensor values to ThingSpeak
void upload(float temp, float lux) {
  // Reconnect to WiFi if the connection was lost
  if (WiFi.status() != WL_CONNECTED) {
    connectWiFi();
  }

  // Put the temperature and light values into ThingSpeak fields
  ThingSpeak.setField(1, temp);
  ThingSpeak.setField(3, lux);

  int result = ThingSpeak.writeFields(channelID, apiKey);

  if (result == 200) {
    Serial.println("Uploaded");
  } else {
    Serial.print("Upload failed, code: ");
    Serial.println(result);
  }
}
