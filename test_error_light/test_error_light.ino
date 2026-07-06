const int ERROR_LED = D6;

void setup() {
  pinMode(ERROR_LED, OUTPUT);
}

void loop() {
  digitalWrite(ERROR_LED, HIGH);
  delay(500);
  digitalWrite(ERROR_LED, LOW);
  delay(500);
}
