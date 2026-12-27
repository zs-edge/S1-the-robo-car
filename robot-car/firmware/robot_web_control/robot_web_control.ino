// Wi-Fi controlled robot: ESP32 + DRV8833 + HC-SR04
// The ESP32 makes its own Wi-Fi network and serves a control page.
//
// HOW TO USE
//   1. Set BOARD_S3 below (0 = classic ESP32, 1 = ESP32-S3). Copy secrets.h.example to secrets.h and set AP_PASS and CMD_KEY.
//   2. Upload with ESP32 board package 3.0 or newer.
//   3. On your phone join the Wi-Fi network "RobotCar".
//   4. Open http://192.168.4.1 in the browser. It asks once for the key, then you can drive. Hold a button to move.
//
// SECURITY
//   Every /cmd and /dist request must carry the secret key (k=...). Requests without the
//   right key are refused with 403. The key is NOT built into the page: the operator types
//   it in once and the browser remembers it, so another device that loads the page cannot
//   drive the car without knowing the key.
//   Limit to know about: plain HTTP sends the key as readable text, so this is an extra
//   layer, not a perfect lock. The Wi-Fi password is still the main barrier, and a real
//   product would use HTTPS. Good enough to show the attack is closed for this project.
//
// WIRING (DRV8833)
//   AIN1 -> IN1, AIN2 -> IN2   (left motors on OUT1/OUT2)
//   BIN1 -> IN3, BIN2 -> IN4   (right motors on OUT3/OUT4)
//   STBY pin -> SLP / nSLEEP   (must be HIGH or the driver stays asleep)
//   Battery + -> driver motor supply (VCC/VM), battery - and ESP32 GND -> driver GND
//   The DRV8833 has no separate PWM pins: speed is PWM on the IN pins.
//
// ECHO still needs the 1k/2k voltage divider (it outputs 5V).

#include <WiFi.h>
#include <WebServer.h>

#define BOARD_S3 1              // 0 = classic ESP32, 1 = ESP32-S3 (N16R8)

#if BOARD_S3
  // Avoids GPIO 26-37 (flash/PSRAM) and the USB/boot pins on the S3
  const int AIN1 = 4,  AIN2 = 5;
  const int BIN1 = 7,  BIN2 = 15;
  const int STBY = 17;
  const int TRIG = 18, ECHO = 8;
#else
  const int AIN1 = 26, AIN2 = 27;
  const int BIN1 = 16, BIN2 = 17;
  const int STBY = 33;
  const int TRIG = 18, ECHO = 19;
#endif

const char* AP_SSID = "RobotCar";
// AP_PASS and CMD_KEY live in secrets.h (git-ignored). Copy secrets.h.example to secrets.h and set your own.
#include "secrets.h"

const int STOP_DIST_CM = 20;     // auto mode turns when closer than this
const int TURN_MS = 450;         // tweak for roughly a 90 degree turn
const unsigned long FAILSAFE_MS = 500;   // stop if no command arrives

WebServer server(80);
int speed = 180;
bool autoMode = false;
float lastDist = 999;
unsigned long lastCmdMs = 0, lastDistMs = 0;

const char PAGE[] PROGMEM = R"rawliteral(
<!DOCTYPE html><html><head>
<meta name="viewport" content="width=device-width, initial-scale=1, user-scalable=no">
<title>Robot</title>
<style>
body{font-family:sans-serif;background:#111;color:#eee;text-align:center;margin:0;padding:16px}
button{width:90px;height:90px;margin:6px;font-size:28px;border:0;border-radius:16px;
background:#2d6cdf;color:#fff;touch-action:none;user-select:none;-webkit-user-select:none}
button:active{background:#1d4ba0}
.wide{width:150px;height:56px;font-size:18px;background:#444}
#dist{font-size:28px;margin:12px}
input{width:80%}
</style></head><body oncontextmenu="return false">
<h2>Robot control</h2>
<div id="dist">-- cm</div>
<div><button id="F">&#9650;</button></div>
<div><button id="L">&#9664;</button><button id="S" style="background:#c0392b">&#9632;</button><button id="R">&#9654;</button></div>
<div><button id="B">&#9660;</button></div>
<p>Speed <input id="spd" type="range" min="100" max="255" value="180"></p>
<button class="wide" onclick="send('A')">Auto mode</button>
<button class="wide" onclick="send('S')">Manual</button>
<button class="wide" onclick="setKey()">Change key</button>
<script>
// The key is kept only in this browser, never written into the page the server sends.
let K = localStorage.getItem('rk') || '';
function needKey(){ if(!K){ setKey(); } return K; }
function setKey(){ K = prompt('Enter robot key') || ''; localStorage.setItem('rk', K); }
function denied(r){ if(r.status===403){ alert('Wrong key'); K=''; localStorage.removeItem('rk'); setKey(); return true; } return false; }

let timer=null;
function send(c){
  fetch('/cmd?c='+c+'&s='+document.getElementById('spd').value+'&k='+encodeURIComponent(K))
    .then(denied).catch(()=>{});
}
function hold(c){send(c);clearInterval(timer);timer=setInterval(()=>send(c),150);}
function release(){clearInterval(timer);timer=null;send('S');}
['F','B','L','R'].forEach(c=>{
  const b=document.getElementById(c);
  b.addEventListener('pointerdown',e=>{e.preventDefault();hold(c);});
  ['pointerup','pointerleave','pointercancel'].forEach(ev=>b.addEventListener(ev,release));
});
document.getElementById('S').addEventListener('pointerdown',()=>send('S'));
setInterval(()=>{fetch('/dist?k='+encodeURIComponent(K)).then(r=>{
  if(denied(r)) return '';
  return r.text();
}).then(t=>{
  if(t!=='') document.getElementById('dist').textContent=(t>400?'clear':t+' cm');
}).catch(()=>{});},500);

needKey();
</script></body></html>
)rawliteral";

// True only if the request carried the correct secret key.
bool authed() {
  return server.hasArg("k") && server.arg("k") == CMD_KEY;
}

float readDistanceCm() {
  digitalWrite(TRIG, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG, LOW);
  long us = pulseIn(ECHO, HIGH, 30000);
  if (us == 0) return 999;
  return us * 0.0343 / 2;
}

// DRV8833: PWM goes on one input while the other stays low.
// sp: -255..255, negative = reverse
void setMotor(int in1, int in2, int sp) {
  if (sp > 0)      { analogWrite(in1, sp);  analogWrite(in2, 0); }
  else if (sp < 0) { analogWrite(in1, 0);   analogWrite(in2, -sp); }
  else             { analogWrite(in1, 0);   analogWrite(in2, 0); }
}

void drive(int left, int right) {
  setMotor(AIN1, AIN2, left);
  setMotor(BIN1, BIN2, right);
}

// Waits while still serving the web page. Returns false if auto mode was switched off.
bool pause(int ms) {
  unsigned long t = millis();
  while (millis() - t < (unsigned long)ms) {
    server.handleClient();
    if (!autoMode) return false;
    delay(1);
  }
  return true;
}

void autoStep() {
  lastDist = readDistanceCm();
  if (lastDist < STOP_DIST_CM) {
    drive(0, 0);              if (!pause(100)) return;
    drive(-speed, -speed);    if (!pause(300)) return;
    drive(speed, -speed);     if (!pause(TURN_MS)) return;
    drive(0, 0);
  } else {
    drive(speed, speed);
  }
}

void handleCmd() {
  if (!authed()) { server.send(403, "text/plain", "forbidden"); return; }   // no key, no control
  String c = server.arg("c");
  if (server.hasArg("s")) speed = constrain(server.arg("s").toInt(), 80, 255);
  lastCmdMs = millis();
  if (c == "A") {
    autoMode = true;
  } else {
    autoMode = false;
    if (c == "F") drive(speed, speed);
    else if (c == "B") drive(-speed, -speed);
    else if (c == "L") drive(-speed, speed);
    else if (c == "R") drive(speed, -speed);
    else drive(0, 0);
  }
  server.send(200, "text/plain", "ok");
}

void handleDist() {
  if (!authed()) { server.send(403, "text/plain", "forbidden"); return; }   // no key, no data
  server.send(200, "text/plain", String((int)lastDist));
}

void setup() {
  Serial.begin(115200);
  int outputs[] = {AIN1, AIN2, BIN1, BIN2, STBY, TRIG};
  for (int p : outputs) pinMode(p, OUTPUT);
  pinMode(ECHO, INPUT);
  digitalWrite(STBY, HIGH);   // wakes the DRV8833 (SLP/nSLEEP)
  drive(0, 0);

  WiFi.softAP(AP_SSID, AP_PASS);
  Serial.print("Open http://");
  Serial.println(WiFi.softAPIP());

  server.on("/", []() { server.send_P(200, "text/html", PAGE); });
  server.on("/cmd", handleCmd);
  server.on("/dist", handleDist);
  server.begin();
}

void loop() {
  server.handleClient();
  if (autoMode) {
    autoStep();
  } else {
    if (millis() - lastCmdMs > FAILSAFE_MS) drive(0, 0);   // dropped connection = stop
    if (millis() - lastDistMs > 200) {
      lastDist = readDistanceCm();
      lastDistMs = millis();
    }
  }
}
