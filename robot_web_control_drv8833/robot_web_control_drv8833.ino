// ORIGINAL VERSION, BEFORE THE SECURITY FIX
// Kept to show what was attacked: /cmd and /dist have no key check, so anyone on the Wi-Fi can use them.
// Use robot_web_control.ino instead. It has the secret key lock.
//
// Wi-Fi controlled robot: ESP32 + DRV8833 + HC-SR04
// The ESP32 makes its own Wi-Fi network and serves a control page.
//
// HOW TO USE
//   1. Set BOARD_S3 below (0 = classic ESP32, 1 = ESP32-S3) and change AP_PASS.
//   2. Upload with ESP32 board package 3.0 or newer.
//   3. On your phone join the Wi-Fi network "RobotCar".
//   4. Open http://192.168.4.1 in the browser. Hold a button to drive.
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
const char* AP_PASS = "your-password-here";   // set your own, at least 8 characters, and never upload the real one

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
<script>
let timer=null;
function send(c){fetch('/cmd?c='+c+'&s='+document.getElementById('spd').value).catch(()=>{});}
function hold(c){send(c);clearInterval(timer);timer=setInterval(()=>send(c),150);}
function release(){clearInterval(timer);timer=null;send('S');}
['F','B','L','R'].forEach(c=>{
  const b=document.getElementById(c);
  b.addEventListener('pointerdown',e=>{e.preventDefault();hold(c);});
  ['pointerup','pointerleave','pointercancel'].forEach(ev=>b.addEventListener(ev,release));
});
document.getElementById('S').addEventListener('pointerdown',()=>send('S'));
setInterval(()=>{fetch('/dist').then(r=>r.text()).then(t=>{
  document.getElementById('dist').textContent=(t>400?'clear':t+' cm');}).catch(()=>{});},500);
</script></body></html>
)rawliteral";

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
  server.on("/dist", []() { server.send(200, "text/plain", String((int)lastDist)); });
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
