#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <secrets.h>

const int LDR_PIN    = D5;
const int ERROR_LED  = D6;  // your red LED
const int STATUS_LED = D4;  // built-in LED

ESP8266WebServer server(80);

void handleStatus() {
  int raw = digitalRead(LDR_PIN);
  bool lightOn = (raw == LOW);
  String json = "{\"light\": " + String(lightOn ? "true" : "false") +
                ", \"raw\": " + String(raw) + "}";
  server.send(200, "application/json", json);
}

void handleRoot() {
  int raw = digitalRead(LDR_PIN);
  String page = "<h2>Light Module</h2>";
  page += "<p>Light detected: " + String(raw == LOW ? "YES" : "NO") + "</p>";
  page += "<p>WiFi signal: " + String(WiFi.RSSI()) + " dBm</p>";
  server.send(200, "text/html", page);
}

void connectWiFi() {
  WiFi.config(local_IP, gateway, subnet);
  WiFi.begin(ssid, password);
  Serial.print("Connecting");

  int attempts = 0;
  while (WiFi.status() != WL_CONNECTED) {
    // Blink error LED while trying to connect
    digitalWrite(ERROR_LED, HIGH);
    delay(300);
    digitalWrite(ERROR_LED, LOW);
    delay(200);
    Serial.print(".");
    attempts++;

    if (attempts > 40) {
      Serial.println("\nCould not connect. Restarting...");
      delay(1000);
      ESP.restart();
    }
  }

  // Connected — clear error, confirm on built-in LED
  digitalWrite(ERROR_LED, LOW);
  digitalWrite(STATUS_LED, LOW); // active low: solid on = healthy
  Serial.println("\nConnected: " + WiFi.localIP().toString());
}

void setup() {
  Serial.begin(115200);
  pinMode(LDR_PIN, INPUT);
  pinMode(ERROR_LED, OUTPUT);
  pinMode(STATUS_LED, OUTPUT);

  digitalWrite(ERROR_LED, LOW);   // off
  digitalWrite(STATUS_LED, HIGH); // off (active low)

  Serial.println("\nBooting...");
  connectWiFi();

  server.on("/", handleRoot);
  server.on("/status", handleStatus);
  server.begin();
  Serial.println("Server ready");
}

void loop() {
  // If WiFi drops, light the error LED and reconnect
  if (WiFi.status() != WL_CONNECTED) {
    digitalWrite(ERROR_LED, HIGH);
    digitalWrite(STATUS_LED, HIGH); // built-in off
    Serial.println("WiFi lost, reconnecting...");
    connectWiFi();
  }

  server.handleClient();
}
