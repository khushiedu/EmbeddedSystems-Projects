#include <WiFiNINA.h>
#include <ArduinoMqttClient.h>

// WiFi login details
char ssid[] = "S20FE";
char pass[] = "khushi2006";

WiFiClient wifiClient;
MqttClient mqttClient(wifiClient);

// MQTT config
const char broker[]    = "broker.emqx.io"; 
int port               = 1883;              
const char topicWave[] = "ES/Khushi/Wave";  // topic to send/receive wave messages
const char topicPat[]  = "ES/Khushi/Pat";   // topic to send/receive pat messages
const char myName[]    = "Khushi";         

// Pins connected to the sensor and LEDs
const int trigPin      = 5;  
const int echoPin      = 4;  
const int ledBathroom  = 8;  
const int ledHallway   = 10; 

// Gesture detection 
const int Pat_Distance   = 5;   
const int Wave_min_Distance = 10; 
const unsigned long Gesture_Cooldown = 2000; 
unsigned long lastGestureTime = 0; 

void setup() {
  Serial.begin(9600); 
  while (!Serial) { ; } 

  setupPins();
  connectToWiFi();          
  connectToBroker(); 
  // Listen for messages on both topics
  mqttClient.subscribe(topicWave);
  mqttClient.subscribe(topicPat);

  mqttClient.onMessage(onMqttMessage);
}

void loop() {
  mqttClient.poll(); // keeps checking for incoming MQTT messages

  long distance = readDistanceCM(); 
  checkForGesture(distance);        
}

void setupPins() {
  pinMode(trigPin, OUTPUT);
  pinMode(echoPin, INPUT);
  pinMode(ledBathroom, OUTPUT);
  pinMode(ledHallway, OUTPUT);
}

void connectToWiFi() {
  Serial.print("Connecting to WiFi: ");
  Serial.println(ssid);

  while (WiFi.begin(ssid, pass) != WL_CONNECTED) {
    Serial.print(".");
    delay(1000);
  }
  Serial.println("Connected to WiFi");
}

// Connects the Arduino to the MQTT broker
void connectToBroker() {
  Serial.print("Connecting to MQTT broker: ");
  Serial.println(broker);

  mqttClient.setId("khushiiiii2006"); 

  if (!mqttClient.connect(broker, port)) {
    Serial.print("MQTT connection failed! ");
    Serial.println(mqttClient.connectError());
    while (1); 
  }
  Serial.println("Connected to MQTT broker!");
}

// Sends an ultrasonic pulse and calculates distance from the echo
long readDistanceCM() {

  digitalWrite(trigPin, LOW);
  delayMicroseconds(2);
  digitalWrite(trigPin, HIGH);
  delayMicroseconds(10);
  digitalWrite(trigPin, LOW);

  // Measure how long it took for the pulse to bounce back
  long duration = pulseIn(echoPin, HIGH, 30000); 
  long distanceCM = duration * 0.034 / 2;        // convert time into distance (cm)

  return distanceCM;
}

// Decides whether the current reading is a pat or a wave
void checkForGesture(long currentDistance) {
  if (millis() - lastGestureTime < Gesture_Cooldown) {
    return;
  }

  // PAT
  if (currentDistance > 0 && currentDistance <= Pat_Distance) {
    publishGesture(topicPat);   // tell the broker a pat happened
    lastGestureTime = millis(); // reset the cooldown timer
    return;
  }

  // WAVE
  long minDist = currentDistance;
  long maxDist = currentDistance;

  for (int i = 0; i < 10; i++) {
    long d = readDistanceCM();
    if (d > 0) {
      if (d < minDist) minDist = d; 
      if (d > maxDist) maxDist = d; 
    }
    delay(100);
  }

  if ((maxDist - minDist) >= Wave_min_Distance) {
    publishGesture(topicWave);
    lastGestureTime = millis();
  }
}

// Sends a message to the given MQTT topic 
void publishGesture(const char* topic) {
  Serial.print("Publishing to ");
  Serial.print(topic);
  Serial.print(": ");
  Serial.println(myName);

  mqttClient.beginMessage(topic);
  mqttClient.print(myName);
  mqttClient.endMessage();
}

// Runs automatically whenever a message arrives on a topic we're subscribed to
void onMqttMessage(int messageSize) {
  String topic = mqttClient.messageTopic();   
  String message = readMqttMessage();        

  Serial.print("Received on topic: ");
  Serial.println(topic);
  Serial.print("Message: ");
  Serial.println(message);

  // Turn lights ON for a wave, OFF for a pat
  if (topic == topicWave) {
    setLights(true);
  } else if (topic == topicPat) {
    setLights(false);
  }
}

String readMqttMessage() {
  String message = "";
  while (mqttClient.available()) {
    message += (char)mqttClient.read();
  }
  return message;
}

// Turns both LEDs on or off together
void setLights(bool on) {
  if (on) {
    digitalWrite(ledBathroom, HIGH);
    digitalWrite(ledHallway, HIGH);
  } else {
    digitalWrite(ledBathroom, LOW);
    digitalWrite(ledHallway, LOW);
  }
}
