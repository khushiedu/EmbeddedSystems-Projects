const int button = 5;
const int porch = 3;
const int hallway = 4;

void setup()
{
  pinMode(button, INPUT_PULLUP);
  pinMode(porch, OUTPUT);
  pinMode(hallway, OUTPUT);
}

void loop()
{
  if (digitalRead(button) == LOW)
  {
    turnLightsOn();
    holdPorchLight();
    holdHallwayLight();
  }
}
void turnLightsOn()
{
  digitalWrite(porch, HIGH);
  digitalWrite(hallway, HIGH);
}

void holdPorchLight()
{
  delay(30000);
  digitalWrite(porch, LOW);
}

void holdHallwayLight()
{
  delay(30000);
  digitalWrite(hallway, LOW);
}