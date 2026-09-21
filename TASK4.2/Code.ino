#include <WiFiNINA.h>
#include <ArduinoHttpClient.h>

#define SECRET_SSID "S20FE"
#define SECRET_PASS "khushi2006"
#define FIREBASE_HOST "d-task-451ae-default-rtdb.firebaseio.com"

const int LIVING_ROOM_PIN = 2;
const int BATHROOM_PIN = 3;
const int CLOSET_PIN = 4;

const int CHECK_INTERVAL = 300; 

//global objects and state.
WiFiSSLClient wifiClient;
HttpClient http(wifiClient, FIREBASE_HOST, 443);

// The board remembers the real state of each LED
bool livingRoomOn = false;
bool bathroomOn = false;
bool closetOn = false;

 //WiFi
void connectWiFi() {
  while (WiFi.status() != WL_CONNECTED) {
    Serial.println("Connecting to WiFi...");
    WiFi.begin(SECRET_SSID, SECRET_PASS);
    delay(5000);
  }
  Serial.println("WiFi connected");
}
//Firebase 
// Writes a value to a path. Returns true if it worked.
bool firebasePut(String path, String body) {
  int err = http.put(path, "application/json", body);
  if (err != 0) {
    Serial.println("PUT failed, error code: " + String(err));
    http.stop(); 
    return false;
  }
  int status = http.responseStatusCode();
  http.responseBody(); 

  if (status != 200) {
    Serial.println("PUT got status: " + String(status));
    return false;
  }
  return true;
}
// Reads a value from a path
String firebaseGet(String path) {
  int err = http.get(path);
  if (err != 0) {
    Serial.println("GET failed, error code: " + String(err));
    http.stop(); 
    return "";
  }
  int status = http.responseStatusCode();
  String body = http.responseBody();

  if (status != 200) {
    Serial.println("GET got status: " + String(status));
    return "";
  }
  return body;
}
//  LEDs
// Turns one LED on or off, then reports it
void setLed(int pin, bool isOn, String stateName) {
  String text;
  if (isOn) {
    digitalWrite(pin, HIGH);
    text = "true";
  } else {
    digitalWrite(pin, LOW);
    text = "false";
  }
  firebasePut("/state/" + stateName + ".json", text);
}
//takes a room name and toggles that LED
void toggleLed(String room) {
  if (room == "living room") {
    livingRoomOn = !livingRoomOn;
    setLed(LIVING_ROOM_PIN, livingRoomOn, "livingRoom");
  } else if (room == "bathroom") {
    bathroomOn = !bathroomOn;
    setLed(BATHROOM_PIN, bathroomOn, "bathroom");
  } else if (room == "closet") {
    closetOn = !closetOn;
    setLed(CLOSET_PIN, closetOn, "closet");
  } else {
    Serial.println("Unknown room, ignored: " + room);
  }
}
//Commands 
// Returns the room name from /command, or "" if there is none
String readCommand() {
  String body = firebaseGet("/command.json");

  body.trim();
  body.replace("\"", "");
  if (body == "null") {
    return "";
  }
  return body;
}
// Empties /command so the same room can be toggled again.
bool clearCommand() {
  for (int attempt = 0; attempt < 3; attempt++) {
    if (firebasePut("/command.json", "\"\"")) {
      return true;
    }
  }
  return false;
}
// Checks for a command, switches the LED, then clears it
void handleCommand() {
  String room = readCommand();
  if (room == "") {
    return; 
  }
  Serial.println("Command received: " + room);

  toggleLed(room);  
  clearCommand();
}
void setup() {
  Serial.begin(9600);

  pinMode(LIVING_ROOM_PIN, OUTPUT);
  pinMode(BATHROOM_PIN, OUTPUT);
  pinMode(CLOSET_PIN, OUTPUT);

  http.connectionKeepAlive(); 
  connectWiFi();

  // Start with all LEDs off, and tell the database so
  setLed(LIVING_ROOM_PIN, false, "livingRoom");
  setLed(BATHROOM_PIN, false, "bathroom");
  setLed(CLOSET_PIN, false, "closet");
}

void loop() {
  if (WiFi.status() != WL_CONNECTED) {
    connectWiFi();
  }
 handleCommand();
  delay(CHECK_INTERVAL);
}
