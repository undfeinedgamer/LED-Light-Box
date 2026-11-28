/*
  LED Light Box firmware
  Waveshare ESP32-S3-Zero + WS2812B LED strip, with Wi-Fi phone control

  BEFORE UPLOADING: check the Settings section below.
    NUM_LEDS       = how many LEDs are in your box (default 39)
    DATA_PIN       = GPIO the strip's data wire is on (default 4)
    PSU_MILLIAMPS  = current limit for your power source (default 1500 for a 2 A USB charger)

  WIRING (USB powered)
    Plug the S3-Zero into a USB wall charger (5 V, 2 A or more).
    Strip RED   (+5V)  -> S3-Zero 5V pin
    Strip WHITE (GND)  -> S3-Zero GND pin
    Strip GREEN (DIN)  -> 330 ohm resistor -> S3-Zero GPIO 4
    Recommended: 1000 uF capacitor across +5V / GND at the strip input.
    The code caps total current (PSU_MILLIAMPS) so USB isn't overloaded.

  WI-FI
    First boot (or if home Wi-Fi can't be reached): the board makes its own
    network called "LightBox-Setup". Join it on your phone, a setup page opens
    (or browse to http://192.168.4.1), pick your home Wi-Fi and enter the password.
    The page then shows the light box's address. After that, on your home Wi-Fi,
    open  http://lightbox.local  (or the IP address shown) to control the lights.
    Your Wi-Fi password is stored only on the board, not in this file.

  BOOT BUTTON (GPIO 0)
    tap            = next effect
    hold 0.6-5 s   = step brightness
    hold > 5 s     = forget Wi-Fi and restart into setup mode

  ARDUINO IDE SETUP
    Board: "ESP32S3 Dev Module" (esp32 by Espressif, 3.x), USB CDC On Boot: Enabled
    Library: FastLED (3.9 or newer)
*/

#include <FastLED.h>
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <Preferences.h>

// ---------- Settings ----------
#define DATA_PIN        4
#define NUM_LEDS        39
#define LED_TYPE        WS2812B
#define COLOR_ORDER     GRB
#define BUTTON_PIN      0
#define PSU_VOLTS       5
#define PSU_MILLIAMPS   1500     // USB budget: 1500 for a 2 A charger. PC USB port: use 400.
                                 // Don't go above ~2000 — the S3-Zero's USB-C/traces are small.
#define HOSTNAME        "lightbox"         // -> http://lightbox.local
#define SETUP_AP_NAME   "LightBox-Setup"

CRGB leds[NUM_LEDS];
WebServer server(80);
DNSServer dns;
Preferences prefs;

// ---------- State (saved to flash) ----------
bool     powerOn    = true;
uint8_t  effect     = 0;
uint8_t  brightness = 128;
uint8_t  speed      = 50;                  // 1..100
CRGB     solidColor = CRGB(255, 140, 50);  // warm white

const char* EFFECT_NAMES[] = {
  "Rainbow", "Rainbow Glitter", "Confetti", "Sinelon",
  "Juggle", "BPM", "Fire", "Solid Color"
};
const uint8_t NUM_EFFECTS = sizeof(EFFECT_NAMES) / sizeof(EFFECT_NAMES[0]);
const uint8_t SOLID_EFFECT = 7;

bool     setupMode   = false;
uint32_t saveAt      = 0;   // delayed save so slider drags don't hammer flash
uint32_t restartAt   = 0;
String   scannedSSIDs;      // <option> list for the setup page
uint8_t  hue = 0;

// ---------- Effects ----------
void rainbow()        { fill_rainbow(leds, NUM_LEDS, hue++, max(1, 255 / NUM_LEDS)); }
void rainbowGlitter() { rainbow(); if (random8() < 80) leds[random16(NUM_LEDS)] += CRGB::White; }

void confetti() {
  fadeToBlackBy(leds, NUM_LEDS, 10);
  leds[random16(NUM_LEDS)] += CHSV(hue++ + random8(64), 200, 255);
}

void sinelon() {
  fadeToBlackBy(leds, NUM_LEDS, 20);
  leds[beatsin16(13, 0, NUM_LEDS - 1)] += CHSV(hue++, 255, 192);
}

void juggle() {
  fadeToBlackBy(leds, NUM_LEDS, 20);
  uint8_t dothue = 0;
  for (int i = 0; i < 8; i++) {
    leds[beatsin16(i + 7, 0, NUM_LEDS - 1)] |= CHSV(dothue, 200, 255);
    dothue += 32;
  }
}

void bpm() {
  CRGBPalette16 palette = PartyColors_p;
  uint8_t beat = beatsin8(62, 64, 255);
  for (int i = 0; i < NUM_LEDS; i++)
    leds[i] = ColorFromPalette(palette, hue + (i * 2), beat - hue + (i * 10));
  hue++;
}

void fire() {
  // Fire2012 by Mark Kriegsman, mirrored from both ends toward the middle
  static uint8_t heat[(NUM_LEDS + 1) / 2];
  const int half = (NUM_LEDS + 1) / 2;
  for (int i = 0; i < half; i++) heat[i] = qsub8(heat[i], random8(0, ((55 * 10) / half) + 2));
  for (int k = half - 1; k >= 2; k--) heat[k] = (heat[k - 1] + heat[k - 2] + heat[k - 2]) / 3;
  if (random8() < 120) { int y = random8(min(7, half)); heat[y] = qadd8(heat[y], random8(160, 255)); }
  for (int j = 0; j < half; j++) {
    CRGB c = HeatColor(heat[j]);
    leds[j] = c;
    leds[NUM_LEDS - 1 - j] = c;
  }
}

void solid() { fill_solid(leds, NUM_LEDS, solidColor); }

void runEffect() {
  switch (effect) {
    case 0: rainbow();        break;
    case 1: rainbowGlitter(); break;
    case 2: confetti();       break;
    case 3: sinelon();        break;
    case 4: juggle();         break;
    case 5: bpm();            break;
    case 6: fire();           break;
    default: solid();         break;
  }
}

// ---------- Saved settings ----------
void loadSettings() {
  powerOn    = prefs.getBool("p", true);
  effect     = prefs.getUChar("e", 0) % NUM_EFFECTS;
  brightness = prefs.getUChar("b", 128);
  speed      = constrain(prefs.getUChar("s", 50), 1, 100);
  uint32_t c = prefs.getUInt("c", 0xFF8C32);
  solidColor = CRGB((c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF);
}

void saveSettings() {
  prefs.putBool("p", powerOn);
  prefs.putUChar("e", effect);
  prefs.putUChar("b", brightness);
  prefs.putUChar("s", speed);
  prefs.putUInt("c", ((uint32_t)solidColor.r << 16) | ((uint32_t)solidColor.g << 8) | solidColor.b);
}

void markChanged() { saveAt = millis() + 3000; }

// ---------- Web pages ----------
const char CONTROL_PAGE[] PROGMEM = R"HTML(<!DOCTYPE html><html><head>
<meta name="viewport" content="width=device-width,initial-scale=1"><title>Light Box</title>
<style>
body{font-family:system-ui,sans-serif;background:#111;color:#eee;margin:0 auto;padding:16px;max-width:480px}
h1{font-size:22px;margin:4px 0 16px}
.card{background:#1d1d1d;border-radius:12px;padding:14px;margin-bottom:12px}
label{display:flex;justify-content:space-between;font-size:14px;color:#aaa;margin-bottom:10px}
input[type=range]{width:100%;height:28px}
input[type=color]{width:100%;height:52px;border:none;background:none;padding:0}
.grid{display:grid;grid-template-columns:1fr 1fr;gap:8px}
button{padding:14px;border:none;border-radius:10px;background:#2c2c2c;color:#eee;font-size:15px}
button.on{background:#3b82f6;color:#fff}
#pwr{width:100%;font-size:18px}
</style></head><body>
<h1>Light Box</h1>
<div class="card"><button id="pwr">...</button></div>
<div class="card"><label>Brightness <span id="bv"></span></label><input id="b" type="range" min="1" max="255"></div>
<div class="card"><label>Speed <span id="sv"></span></label><input id="s" type="range" min="1" max="100"></div>
<div class="card"><label>Solid color</label><input id="c" type="color"></div>
<div class="card"><label>Effect</label><div class="grid" id="fx"></div></div>
<script>
const $=id=>document.getElementById(id);let S={},q={},busy=false;
function send(k,v){q[k]=v;if(k=='c')q.e=7;flush();}
function flush(){if(busy||!Object.keys(q).length)return;busy=true;const p=new URLSearchParams(q);q={};
 fetch('/set?'+p).then(r=>r.json()).then(render).catch(()=>{}).finally(()=>{busy=false;flush();});}
function render(st){S=st;$('pwr').textContent=st.p?'Turn Off':'Turn On';$('pwr').className=st.p?'on':'';
 if(document.activeElement!==$('b')){$('b').value=st.b;}$('bv').textContent=$('b').value;
 if(document.activeElement!==$('s')){$('s').value=st.s;}$('sv').textContent=$('s').value;
 if(document.activeElement!==$('c')){$('c').value='#'+st.c;}
 const fx=$('fx');fx.innerHTML='';st.n.forEach((n,i)=>{const x=document.createElement('button');
  x.textContent=n;x.className=i==st.e?'on':'';x.onclick=()=>send('e',i);fx.appendChild(x);});}
$('pwr').onclick=()=>send('p',S.p?0:1);
$('b').oninput=e=>{$('bv').textContent=e.target.value;send('b',e.target.value);};
$('s').oninput=e=>{$('sv').textContent=e.target.value;send('s',e.target.value);};
$('c').oninput=e=>send('c',e.target.value.slice(1));
fetch('/state').then(r=>r.json()).then(render);
</script></body></html>)HTML";

String htmlEscape(const String& s) {
  String o; o.reserve(s.length());
  for (char ch : s) {
    if (ch == '<') o += "&lt;"; else if (ch == '>') o += "&gt;";
    else if (ch == '"') o += "&quot;"; else if (ch == '&') o += "&amp;"; else o += ch;
  }
  return o;
}

String pageWrap(const String& body) {
  return String(F("<!DOCTYPE html><html><head><meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<title>Light Box Setup</title><style>body{font-family:system-ui,sans-serif;background:#111;color:#eee;"
    "max-width:420px;margin:auto;padding:20px}input,button{width:100%;box-sizing:border-box;padding:14px;"
    "margin:6px 0 14px;border-radius:10px;border:none;font-size:16px}button{background:#3b82f6;color:#fff}"
    "a{color:#6ea8ff}</style></head><body>")) + body + F("</body></html>");
}

String stateJson() {
  char col[7]; snprintf(col, sizeof(col), "%02x%02x%02x", solidColor.r, solidColor.g, solidColor.b);
  String j = "{\"p\":" + String(powerOn ? 1 : 0) + ",\"e\":" + effect + ",\"b\":" + brightness +
             ",\"s\":" + speed + ",\"c\":\"" + col + "\",\"n\":[";
  for (uint8_t i = 0; i < NUM_EFFECTS; i++) { if (i) j += ","; j += "\""; j += EFFECT_NAMES[i]; j += "\""; }
  return j + "]}";
}

void handleControl() { server.send_P(200, "text/html", CONTROL_PAGE); }
void handleState()   { server.send(200, "application/json", stateJson()); }

void handleSet() {
  if (server.hasArg("p")) powerOn = server.arg("p").toInt() != 0;
  if (server.hasArg("e")) effect = server.arg("e").toInt() % NUM_EFFECTS;
  if (server.hasArg("b")) brightness = constrain(server.arg("b").toInt(), 1, 255);
  if (server.hasArg("s")) speed = constrain(server.arg("s").toInt(), 1, 100);
  if (server.hasArg("c")) {
    uint32_t c = strtoul(server.arg("c").c_str(), nullptr, 16);
    solidColor = CRGB((c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF);
  }
  markChanged();
  handleState();
}

void handleSetupPage() {
  String body = F("<h2>Light Box Wi-Fi Setup</h2><form action='/save' method='post'>"
                  "<label>Wi-Fi network</label><input name='ssid' list='nets' required autocomplete='off'>"
                  "<datalist id='nets'>");
  body += scannedSSIDs;
  body += F("</datalist><label>Password</label><input name='pass' type='password'>"
            "<button type='submit'>Connect</button></form>"
            "<p><a href='/control'>Control the lights without Wi-Fi setup</a></p>");
  server.send(200, "text/html", pageWrap(body));
}

void handleSave() {
  String ssid = server.arg("ssid"), pass = server.arg("pass");
  WiFi.begin(ssid.c_str(), pass.c_str());
  uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 15000) delay(250);

  if (WiFi.status() == WL_CONNECTED) {
    prefs.putString("ssid", ssid);
    prefs.putString("pass", pass);
    String ip = WiFi.localIP().toString();
    Serial.printf("Connected to %s, IP %s\n", ssid.c_str(), ip.c_str());
    server.send(200, "text/html", pageWrap(
      "<h2>Connected!</h2><p>Write this down: <b style='font-size:22px'>" + ip + "</b></p>"
      "<p>Switch your phone back to <b>" + htmlEscape(ssid) + "</b>, then open:</p>"
      "<p><a href='http://" + ip + "'>http://" + ip + "</a><br>or <b>http://" HOSTNAME ".local</b></p>"
      "<p>The light box restarts in a few seconds.</p>"));
    restartAt = millis() + 8000;
  } else {
    WiFi.disconnect();
    server.send(200, "text/html", pageWrap(
      F("<h2>Couldn't connect</h2><p>Check the network name and password. "
        "Note: the ESP32 only works on 2.4 GHz Wi-Fi.</p><p><a href='/'>Try again</a></p>")));
  }
}

void handleNotFound() {
  if (setupMode) {  // captive portal: send everything to the setup page
    server.sendHeader("Location", "http://192.168.4.1/");
    server.send(302, "text/plain", "");
  } else {
    server.send(404, "text/plain", "Not found");
  }
}

// ---------- Wi-Fi ----------
bool connectSavedWiFi() {
  String ssid = prefs.getString("ssid", "");
  if (ssid.isEmpty()) return false;
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid.c_str(), prefs.getString("pass", "").c_str());
  Serial.printf("Connecting to %s", ssid.c_str());
  uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 20000) {
    fill_solid(leds, NUM_LEDS, CHSV(160, 255, beatsin8(40, 10, 90)));  // breathing blue = connecting
    FastLED.show();
    delay(20);
  }
  Serial.println();
  return WiFi.status() == WL_CONNECTED;
}

void startSetupPortal() {
  setupMode = true;
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(SETUP_AP_NAME);
  dns.start(53, "*", WiFi.softAPIP());

  int n = WiFi.scanNetworks();
  scannedSSIDs = "";
  for (int i = 0; i < n; i++) {
    if (WiFi.SSID(i).length()) scannedSSIDs += "<option value=\"" + htmlEscape(WiFi.SSID(i)) + "\">";
  }
  Serial.printf("Setup mode: join Wi-Fi \"%s\" and open http://192.168.4.1\n", SETUP_AP_NAME);
}

// ---------- Button ----------
void handleButton() {
  static bool lastState = HIGH;
  static uint32_t pressedAt = 0;
  bool state = digitalRead(BUTTON_PIN);

  if (lastState == HIGH && state == LOW) pressedAt = millis();
  if (lastState == LOW && state == HIGH) {
    uint32_t held = millis() - pressedAt;
    if (held > 5000) {
      Serial.println("Forgetting Wi-Fi, restarting into setup mode");
      prefs.remove("ssid");
      prefs.remove("pass");
      fill_solid(leds, NUM_LEDS, CRGB::Red); FastLED.show(); delay(500);
      ESP.restart();
    } else if (held > 600) {
      const uint8_t levels[] = { 32, 64, 128, 200, 255 };
      uint8_t next = levels[0];
      for (uint8_t l : levels) if (l > brightness) { next = l; break; }
      brightness = next;
      markChanged();
    } else if (held > 30) {
      effect = (effect + 1) % NUM_EFFECTS;
      FastLED.clear();
      markChanged();
    }
  }
  lastState = state;
}

// ---------- Main ----------
void setup() {
  Serial.begin(115200);
  pinMode(BUTTON_PIN, INPUT_PULLUP);

  FastLED.addLeds<LED_TYPE, DATA_PIN, COLOR_ORDER>(leds, NUM_LEDS).setCorrection(TypicalLEDStrip);
  FastLED.setMaxPowerInVoltsAndMilliamps(PSU_VOLTS, PSU_MILLIAMPS);
  FastLED.setBrightness(brightness);
  FastLED.clear(true);

  prefs.begin("lightbox", false);
  loadSettings();
  FastLED.setBrightness(brightness);

  WiFi.setHostname(HOSTNAME);
  if (connectSavedWiFi()) {
    WiFi.setSleep(false);
    WiFi.setAutoReconnect(true);
    MDNS.begin(HOSTNAME);
    MDNS.addService("http", "tcp", 80);
    Serial.printf("Connected. Open http://%s or http://%s.local\n",
                  WiFi.localIP().toString().c_str(), HOSTNAME);
  } else {
    startSetupPortal();
  }
  FastLED.clear();

  server.on("/", HTTP_GET, [] { if (setupMode) handleSetupPage(); else handleControl(); });
  server.on("/control", HTTP_GET, handleControl);
  server.on("/state", HTTP_GET, handleState);
  server.on("/set", HTTP_GET, handleSet);
  server.on("/save", HTTP_POST, handleSave);
  server.onNotFound(handleNotFound);
  server.begin();
}

void loop() {
  if (setupMode) dns.processNextRequest();
  server.handleClient();
  handleButton();

  if (saveAt && millis() > saveAt) { saveSettings(); saveAt = 0; }
  if (restartAt && millis() > restartAt) ESP.restart();

  static uint32_t lastFrame = 0;
  uint32_t frameMs = 1000 / (speed + 10);   // speed 1 = slow (~90 ms), 100 = fast (~9 ms)
  if (millis() - lastFrame >= frameMs) {
    lastFrame = millis();
    if (powerOn) {
      runEffect();
      FastLED.setBrightness(brightness);
    } else {
      FastLED.clear();
    }
    FastLED.show();
  }
}
