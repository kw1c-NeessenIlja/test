#include <SPI.h>
#include <Ethernet.h>
#include <Adafruit_NeoPixel.h>
#include <IRremote.hpp>

// ====== CONFIG ======
// CHANGE THESE FOR EACH ARDUINO:
// Arduino 1 (AD1): use mac1 and ip1
// Arduino 2 (AD2): use mac2 and ip2

// Arduino 1 settings
const byte mac1[] PROGMEM = { 0xDE, 0xAD, 0xBE, 0xEF, 0xFE, 0xED };
IPAddress ip1(192, 168, 1, 153);


// Arduino 2 settings
const byte mac2[] PROGMEM = { 0xDE, 0xAD, 0xBE, 0xEF, 0xFE, 0xEE };
IPAddress ip2(192, 168, 1, 178);

// SELECT WHICH ARDUINO THIS IS (1 or 2)
#define ARDUINO_NUMBER 1

#if ARDUINO_NUMBER == 1
#define USE_MAC mac1
#define USE_IP ip1
#else
#define USE_MAC mac2
#define USE_IP ip2
#endif

// LED Strip Configuration
#define NUM_STRIPS 4
#define LEDS_PER_STRIP 270
#define MAX_RGB 200

// Pin assignments for 4 strips
const uint8_t LED_PINS[NUM_STRIPS] = { 21, 20, 19, 18 };

// IR Remote Configuration
#define IR_RECEIVE_PIN 2

// IR command definitions
#define IR_BUTTON_1 69
#define IR_BUTTON_2 70
#define IR_BUTTON_3 71
#define IR_BUTTON_4 68
#define IR_BUTTON_5 64
#define IR_BUTTON_6 67
#define IR_BUTTON_7 7
#define IR_BUTTON_8 21
#define IR_BUTTON_9 9
#define IR_BUTTON_0 25
#define IR_BUTTON_hash 13
#define IR_BUTTON_star 22
#define IR_BUTTON_up 24
#define IR_BUTTON_down 82
#define IR_BUTTON_left 8
#define IR_BUTTON_right 90
#define IR_BUTTON_ok 28

// Light Sensor Configuration
#define LIGHT_SENSOR_PIN A0
#define LIGHT_SAMPLES 10

// ====== STATE FOR EACH STRIP ======
struct StripState {
  uint8_t r;
  uint8_t g;
  uint8_t b;
  uint8_t brightness;
  bool on;
  volatile bool changed;
};

StripState strips[NUM_STRIPS] = {
  { 0, 0, 0, 100, true, false },
  { 0, 0, 0, 100, true, false },
  { 0, 0, 0, 100, true, false },
  { 0, 0, 0, 100, true, false }
};

// ====== IR CONTROL STATE ======
uint8_t activeStrip = 0;    // Currently selected strip for IR control
bool irControlMode = true;  // Allow IR control

// ====== LIGHT SENSOR STATE ======
int lightValue = 0;
unsigned long lastLightRead = 0;
const unsigned long LIGHT_READ_INTERVAL = 100;

// ====== HARDWARE ======
Adafruit_NeoPixel* ledStrips[NUM_STRIPS];
EthernetServer server(80);

// ====== TIMING ======
unsigned long lastUpdate = 0;
const unsigned long UPDATE_INTERVAL = 50;

// ====== UTILITIES ======
inline uint8_t safeValue(int val, uint8_t maxVal) {
  if (val < 0) return 0;
  if (val > maxVal) return maxVal;
  return val;
}

int readLightSensor() {
  long sum = 0;
  for (int i = 0; i < LIGHT_SAMPLES; i++) {
    sum += analogRead(LIGHT_SENSOR_PIN);
    delay(2);
  }
  return sum / LIGHT_SAMPLES;
}

void updateStrip(uint8_t stripIdx) {
  if (stripIdx >= NUM_STRIPS) return;

  StripState& s = strips[stripIdx];
  uint8_t r = s.on ? safeValue((int)s.r * s.brightness / 100, MAX_RGB) : 0;
  uint8_t g = s.on ? safeValue((int)s.g * s.brightness / 100, MAX_RGB) : 0;
  uint8_t b = s.on ? safeValue((int)s.b * s.brightness / 100, MAX_RGB) : 0;

  for (int i = 0; i < LEDS_PER_STRIP; i++) {
    ledStrips[stripIdx]->setPixelColor(i, r, g, b);
  }
  ledStrips[stripIdx]->show();
  s.changed = false;
}

void updateAllStrips() {
  for (uint8_t i = 0; i < NUM_STRIPS; i++) {
    updateStrip(i);
  }
}

void setup() {
  Serial.begin(9600);

  // Initialize IR receiver
  IrReceiver.begin(IR_RECEIVE_PIN);

  // Initialize light sensor pin
  pinMode(LIGHT_SENSOR_PIN, INPUT);

  // Initialize all LED strips
  for (uint8_t i = 0; i < NUM_STRIPS; i++) {
    ledStrips[i] = new Adafruit_NeoPixel(LEDS_PER_STRIP, LED_PINS[i], NEO_GRB + NEO_KHZ800);
    ledStrips[i]->begin();
    ledStrips[i]->clear();
    ledStrips[i]->show();
  }

  byte macBuffer[6];
  memcpy_P(macBuffer, USE_MAC, 6);
  Ethernet.begin(macBuffer, USE_IP);
  server.begin();

  Serial.print(F("Arduino "));
  Serial.print(ARDUINO_NUMBER);
  Serial.print(F(" server at "));
  Serial.println(Ethernet.localIP());
  Serial.println(F("IR Remote Control Active"));
  Serial.println(F("LEFT/RIGHT = Switch strips, OK = Toggle, UP/DOWN = Brightness"));
  Serial.println(F("1-9 = Colors, STAR = All strips, HASH = Active strip only"));

  // Initial update
  updateAllStrips();

  // Initial light reading
  lightValue = readLightSensor();
  Serial.print(F("Light sensor: "));
  Serial.println(lightValue);
}

// ====== IR REMOTE HANDLER ======
void handleIRCommand(int command) {
  if (command == 0) return;

  bool applyToAll = false;

  switch (command) {
    case IR_BUTTON_left:
      // Switch to previous strip
      activeStrip = (activeStrip == 0) ? NUM_STRIPS - 1 : activeStrip - 1;
      Serial.print(F(">>> Active Strip: "));
      Serial.println(activeStrip);
      break;

    case IR_BUTTON_right:
      // Switch to next strip
      activeStrip = (activeStrip + 1) % NUM_STRIPS;
      Serial.print(F(">>> Active Strip: "));
      Serial.println(activeStrip);
      break;

    case IR_BUTTON_star:
      // Apply next command to all strips
      Serial.println(F(">>> Mode: ALL STRIPS"));
      applyToAll = true;
      // Fall through to toggle all

    case IR_BUTTON_ok:
      if (applyToAll) {
        // Toggle all strips
        bool newState = !strips[0].on;
        for (uint8_t i = 0; i < NUM_STRIPS; i++) {
          strips[i].on = newState;
          strips[i].changed = true;
        }
        Serial.print(F(">>> All strips: "));
        Serial.println(newState ? "ON" : "OFF");
      } else {
        // Toggle active strip
        strips[activeStrip].on = !strips[activeStrip].on;
        strips[activeStrip].changed = true;
        Serial.print(F(">>> Strip "));
        Serial.print(activeStrip);
        Serial.print(F(": "));
        Serial.println(strips[activeStrip].on ? "ON" : "OFF");
      }
      break;

    case IR_BUTTON_hash:
      // Apply to active strip only (explicit mode)
      Serial.print(F(">>> Mode: Strip "));
      Serial.println(activeStrip);
      break;

    case IR_BUTTON_up:
      strips[activeStrip].brightness = min(100, strips[activeStrip].brightness + 10);
      strips[activeStrip].changed = true;
      Serial.print(F(">>> Strip "));
      Serial.print(activeStrip);
      Serial.print(F(" Brightness: "));
      Serial.println(strips[activeStrip].brightness);
      break;

    case IR_BUTTON_down:
      strips[activeStrip].brightness = max(10, strips[activeStrip].brightness - 10);
      strips[activeStrip].changed = true;
      Serial.print(F(">>> Strip "));
      Serial.print(activeStrip);
      Serial.print(F(" Brightness: "));
      Serial.println(strips[activeStrip].brightness);
      break;

    case IR_BUTTON_1:
      strips[activeStrip].r = 255;
      strips[activeStrip].g = 0;
      strips[activeStrip].b = 0;
      strips[activeStrip].changed = true;
      Serial.println(F(">>> RED"));
      break;

    case IR_BUTTON_2:
      strips[activeStrip].r = 0;
      strips[activeStrip].g = 255;
      strips[activeStrip].b = 0;
      strips[activeStrip].changed = true;
      Serial.println(F(">>> GREEN"));
      break;

    case IR_BUTTON_3:
      strips[activeStrip].r = 0;
      strips[activeStrip].g = 0;
      strips[activeStrip].b = 255;
      strips[activeStrip].changed = true;
      Serial.println(F(">>> BLUE"));
      break;

    case IR_BUTTON_4:
      strips[activeStrip].r = 255;
      strips[activeStrip].g = 255;
      strips[activeStrip].b = 0;
      strips[activeStrip].changed = true;
      Serial.println(F(">>> YELLOW"));
      break;

    case IR_BUTTON_5:
      strips[activeStrip].r = 0;
      strips[activeStrip].g = 255;
      strips[activeStrip].b = 255;
      strips[activeStrip].changed = true;
      Serial.println(F(">>> CYAN"));
      break;

    case IR_BUTTON_6:
      strips[activeStrip].r = 255;
      strips[activeStrip].g = 0;
      strips[activeStrip].b = 255;
      strips[activeStrip].changed = true;
      Serial.println(F(">>> MAGENTA"));
      break;

    case IR_BUTTON_7:
      strips[activeStrip].r = 255;
      strips[activeStrip].g = 255;
      strips[activeStrip].b = 255;
      strips[activeStrip].changed = true;
      Serial.println(F(">>> WHITE"));
      break;

    case IR_BUTTON_8:
      strips[activeStrip].r = 255;
      strips[activeStrip].g = 128;
      strips[activeStrip].b = 0;
      strips[activeStrip].changed = true;
      Serial.println(F(">>> ORANGE"));
      break;

    case IR_BUTTON_9:
      strips[activeStrip].r = 128;
      strips[activeStrip].g = 0;
      strips[activeStrip].b = 255;
      strips[activeStrip].changed = true;
      Serial.println(F(">>> PURPLE"));
      break;

    case IR_BUTTON_0:
      // Turn off active strip
      strips[activeStrip].on = false;
      strips[activeStrip].changed = true;
      Serial.print(F(">>> Strip "));
      Serial.print(activeStrip);
      Serial.println(F(" OFF"));
      break;
  }
}

// ====== JSON RESPONSE ======
void sendJSON(EthernetClient& client) {
  client.println(F("HTTP/1.1 200 OK"));
  client.println(F("Content-Type: application/json"));
  client.println(F("Access-Control-Allow-Origin: *"));
  client.println(F("Connection: close"));
  client.println();

  client.print(F("{\"status\":\"ok\",\"lightSensor\":"));
  client.print(lightValue);
  client.print(F(",\"activeStrip\":"));
  client.print(activeStrip);
  client.print(F(",\"strips\":["));
  for (uint8_t i = 0; i < NUM_STRIPS; i++) {
    if (i > 0) client.print(F(","));
    client.print(F("{\"pin\":"));
    client.print(i);
    client.print(F(",\"r\":"));
    client.print(strips[i].r);
    client.print(F(",\"g\":"));
    client.print(strips[i].g);
    client.print(F(",\"b\":"));
    client.print(strips[i].b);
    client.print(F(",\"brightness\":"));
    client.print(strips[i].brightness);
    client.print(F(",\"on\":"));
    client.print(strips[i].on ? F("true") : F("false"));
    client.print(F("}"));
  }
  client.println(F("]}"));
}

// ====== JSON PARSER ======
void parseStripJSON(char* json, uint16_t len) {
  char* ptr = json;
  char* end = json + len;
  int currentPin = -1;

  while (ptr < end - 5) {
    if (strncmp(ptr, "\"pin\"", 5) == 0) {
      ptr += 5;
      while (*ptr == ' ' || *ptr == ':') ptr++;
      currentPin = atoi(ptr);
      if (currentPin < 0 || currentPin >= NUM_STRIPS) currentPin = -1;
    } else if (currentPin >= 0 && strncmp(ptr, "\"r\"", 3) == 0) {
      ptr += 3;
      while (*ptr == ' ' || *ptr == ':') ptr++;
      strips[currentPin].r = safeValue(atoi(ptr), 255);
      strips[currentPin].changed = true;
    } else if (currentPin >= 0 && strncmp(ptr, "\"g\"", 3) == 0) {
      ptr += 3;
      while (*ptr == ' ' || *ptr == ':') ptr++;
      strips[currentPin].g = safeValue(atoi(ptr), 255);
      strips[currentPin].changed = true;
    } else if (currentPin >= 0 && strncmp(ptr, "\"b\"", 3) == 0) {
      ptr += 3;
      while (*ptr == ' ' || *ptr == ':') ptr++;
      strips[currentPin].b = safeValue(atoi(ptr), 255);
      strips[currentPin].changed = true;
    } else if (currentPin >= 0 && strncmp(ptr, "\"brightness\"", 12) == 0) {
      ptr += 12;
      while (*ptr == ' ' || *ptr == ':') ptr++;
      strips[currentPin].brightness = safeValue(atoi(ptr), 100);
      strips[currentPin].changed = true;
    } else if (currentPin >= 0 && strncmp(ptr, "\"on\"", 4) == 0) {
      ptr += 4;
      while (*ptr == ' ' || *ptr == ':') ptr++;
      strips[currentPin].on = (strncmp(ptr, "true", 4) == 0);
      strips[currentPin].changed = true;
    }
    ptr++;
  }
}

void handleCORS(EthernetClient& client) {
  client.println(F("HTTP/1.1 200 OK"));
  client.println(F("Access-Control-Allow-Origin: *"));
  client.println(F("Access-Control-Allow-Methods: GET, POST, OPTIONS"));
  client.println(F("Access-Control-Allow-Headers: Content-Type"));
  client.println(F("Connection: close"));
  client.println();
}

// ====== MAIN LOOP ======
void loop() {
  unsigned long now = millis();

  // Handle IR commands
  if (IrReceiver.decode()) {
    int command = IrReceiver.decodedIRData.command;
    Serial.print(F("IR Command: "));
    Serial.println(command);
    handleIRCommand(command);
    IrReceiver.resume();
  }

  // Read light sensor periodically
  if (now - lastLightRead > LIGHT_READ_INTERVAL) {
    lastLightRead = now;
    int newValue = readLightSensor();

    if (abs(newValue - lightValue) > 2) {
      lightValue = newValue;
    }
  }

  // Handle network requests
  EthernetClient client = server.available();
  if (client) {
    bool isPost = false;
    uint16_t contentLength = 0;
    bool headersComplete = false;
    char buffer[64];

    while (client.connected() && !headersComplete) {
      if (!client.available()) {
        delay(1);
        continue;
      }

      uint8_t idx = 0;
      while (client.available() && idx < 63) {
        char c = client.read();
        if (c == '\n') break;
        if (c != '\r') buffer[idx++] = c;
      }
      buffer[idx] = '\0';

      if (idx == 0) {
        headersComplete = true;
        break;
      }

      if (strncmp(buffer, "POST /set", 9) == 0) isPost = true;
      else if (strncmp(buffer, "GET /status", 11) == 0) {
        sendJSON(client);
        client.stop();
        return;
      } else if (strncmp(buffer, "OPTIONS", 7) == 0) {
        handleCORS(client);
        client.stop();
        return;
      } else if (strncmp(buffer, "Content-Length:", 15) == 0) {
        contentLength = atoi(buffer + 15);
      }
    }

    if (isPost && contentLength > 0 && contentLength <= 512) {
      char body[512];
      uint16_t bodyIdx = 0;
      unsigned long start = millis();

      while (bodyIdx < contentLength && (millis() - start) < 5000) {
        if (client.available()) {
          body[bodyIdx++] = client.read();
        }
      }
      body[bodyIdx] = '\0';

      parseStripJSON(body, bodyIdx);
      sendJSON(client);
    } else if (isPost) {
      sendJSON(client);
    }

    client.flush();
    client.stop();
  }

  // Update changed strips
  if (now - lastUpdate > UPDATE_INTERVAL) {
    lastUpdate = now;
    for (uint8_t i = 0; i < NUM_STRIPS; i++) {
      if (strips[i].changed) {
        updateStrip(i);
      }
    }
  }
}