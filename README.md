[README.md](https://github.com/user-attachments/files/36901872/README.md)
# Wi-Fi Obstacle-Avoiding Robot Car (ESP32-S3)

A small 4-wheel robot car that makes its own Wi-Fi network and serves a phone control page. It measures distance with an ultrasonic sensor and has an automatic obstacle-avoidance mode. Built from scratch on a breadboard as a hardware learning project.

![Chassis with ESP32 mounted](robot-car/images/01-chassis.jpg)

## Status

| Part | State |
|---|---|
| ESP32-S3 boots, hosts Wi-Fi `RobotCar`, serves control page at `192.168.4.1` | Working |
| Ultrasonic distance shown live on the page | Working |
| Manual driving, turning and speed control from the phone | Working |
| Motor driver, both channels | Working after a solder repair, see [The big fault](#the-big-fault-a-dead-channel-that-was-not-dead) |
| Auto obstacle-avoidance mode | Working: stops, reverses and turns away from obstacles, see [clip](robot-car/media/auto-mode.mp4) |
| Security of the control channel | Attacked, then fixed with a secret-key lock and re-tested, see [Security testing](#security-testing) |

![First drive on the floor](robot-car/images/12-first-drive.jpg)

[Short clip of the first drive](robot-car/media/first-drive.mp4) (no sound, car on USB power for the ESP32 and batteries for the motors).

In the auto mode [clip](robot-car/media/auto-mode.mp4) the car drives around the room by itself and turns away from obstacles as it gets close to them. That is the code doing its job: when the sensor reads under 20 cm it stops, reverses briefly, turns, and carries on.

Both clips were filmed before the motor driver was repaired, so the car is running on the temporary wiring described in [The big fault](#the-big-fault-a-dead-channel-that-was-not-dead).

![Auto mode running](robot-car/images/13-auto-mode.jpg)

## How it works

1. The ESP32-S3 starts a Wi-Fi access point named `RobotCar` and runs a small web server.
2. A phone joins that network and opens `http://192.168.4.1`. The page has arrow buttons, a speed slider and an Auto mode button.
3. Holding a button sends `/cmd?c=F|B|L|R|S&s=<speed>&k=<key>` repeatedly. The page also polls `/dist` for the distance. Requests without the right key are refused.
4. **Failsafe:** if no command arrives for 500 ms the car stops, so a dropped connection cannot leave it running.
5. **Auto mode:** drive forward; when something is closer than 20 cm, stop, reverse briefly, turn, continue.

![Control page on a phone, showing 50 cm](robot-car/images/06-web-page-distance.jpg)

## Parts

| Part | Notes |
|---|---|
| ESP32-S3 DevKitC-1 clone (N16R8) | Brain and Wi-Fi |
| DRV8833 dual motor driver | Two motors per channel |
| HC-SR04 ultrasonic sensor | Distance, 5 V part |
| 4-wheel acrylic chassis with 4 TT gear motors | Pre-wired motors |
| 4 x AA battery pack | About 5.3 V fresh |
| Full-size and small breadboards, jumper wires | Male-to-male only at first |
| 1 kΩ and 2 kΩ resistors | Voltage divider for the sensor echo pin |
| Multimeter, soldering iron | Used heavily for debugging |

![Breadboard fitted to the chassis](robot-car/images/02-breadboard-on-chassis.jpg)

## Wiring

### ESP32-S3 pins (as in the sketch)

| Signal | GPIO | Goes to |
|---|---|---|
| AIN1 | 4 | Driver IN1 (left motors) |
| AIN2 | 5 | Driver IN2 (left motors) |
| BIN1 | 7 | Driver IN3 (right motors) |
| BIN2 | 15 | Driver IN4 (right motors) |
| STBY | 17 | Driver SLEEP (held HIGH to wake the driver) |
| TRIG | 18 | HC-SR04 TRIG |
| ECHO | 8 | HC-SR04 ECHO **through a voltage divider** |

### Power

- Battery pack positive to the driver's motor supply (VCC), battery negative to the common ground.
- ESP32 ground, driver ground, sensor ground and battery negative are all joined.
- The ESP32 is powered over USB while testing. **Never feed external 5 V into the ESP32's 5V pin while USB is plugged in.**

### Why the voltage divider

The HC-SR04 echo pin outputs 5 V, but ESP32 pins are 3.3 V only. A 1 kΩ and 2 kΩ divider brings the echo signal down to a safe level.

![Resistor divider on the breadboard](robot-car/images/05-voltage-divider.jpg)

![Ultrasonic sensor](robot-car/images/03-ultrasonic-sensor.jpg)

![Sensor mounted at the front on its own small breadboard](robot-car/images/07-sensor-mounted.jpg)

![First full layout on the breadboard](robot-car/images/04-first-layout.jpg)

![Driver close-up with its pin labels](robot-car/images/09-driver-closeup.jpg)

![Wiring in progress](robot-car/images/08-wiring-in-progress.jpg)

![ESP32-S3 pin labels and jumpers](robot-car/images/11-esp32-pins.jpg)

![Motor wiring stage](robot-car/images/10-motor-wiring.jpg)

## Flashing the firmware

1. Install the Arduino IDE and the ESP32 board package (version 3.0 or newer).
2. In `robot-car/firmware/robot_web_control/`, copy `secrets.h.example` to `secrets.h`. Set your own Wi-Fi password (at least 8 characters) and your own secret key.
3. Select the ESP32-S3 board, set `BOARD_S3` to `1` in the sketch, and upload.
4. Join `RobotCar` on your phone and open `http://192.168.4.1`. Enter your secret key once, then **hold** a button to drive.

Never upload `secrets.h` or commit a real password or key.

## Problems and fixes

Real faults hit during the build, and what fixed them. Kept here because they were the most educational part.

| Problem | Cause | Fix |
|---|---|---|
| ESP32 5 V pin had no supply | The board's IN-OUT solder pad was open | Bridged the IN-OUT pad; 5V reads about 4.75 V |
| Sensor echo pin at unsafe voltage | HC-SR04 echo is 5 V | Added 1 kΩ / 2 kΩ divider |
| Multimeter beep tests gave wrong answers | Tests done with power still connected | Rule: USB unplugged and batteries out for continuity tests |
| Wires in the wrong breadboard row | Row numbers counted differently from the photos | Identify pins by position and by beep or voltage test, not by row number |
| Only one wheel spun at first | One motor wire in the wrong hole, plus speed too low to start the motors | Fixed the wire; TT motors need a high PWM value to start |
| Four motors on one channel cut out | Overloaded the driver | Design rule: two motors per channel |
| Left motors ran against the right ones | Motors are mounted mirrored | Swapped red and black on the left motors |
| **Left driver channel gave no output** | One badly soldered joint on the driver board | Found the bad joint and re-soldered it; the full story is below |

## The big fault: a dead channel that was not dead

**Symptom:** the left channel of the DRV8833 (OUT1/OUT2) gave no output, so the left wheels never moved. The right channel (OUT3/OUT4) worked perfectly.

**Narrowing it down with the multimeter:**

1. The ESP32 pin read 3.01 V, and beep tests showed the wires reached the driver pads.
2. The left motors spun when moved to the right channel, so the motors were fine.
3. With 3.3 V put straight onto the IN1 pad, the pad read 3.29 V but OUT1/OUT2 stayed at 0 V. That ruled out the ESP32 and the wires, so the fault was on the driver board.

**Wrong turn:** a first pass of re-soldering the header pins did not fix it, so the channel was written off as dead.

**Keeping it moving anyway:** I ran all four motors from the one good channel. The left motors needed their red and black wires swapped, because the motors are mounted mirrored. At first the car only went forward and back, so I worked out how the current would flow and swapped two of the motor leads to get it turning. It drove, turned and ran auto mode like this, but only well at full speed, because four motors were sharing one channel.

**The real cause:** one spot on the driver was not soldered properly. Once that joint was fixed, the left channel worked again. The chip was never dead.

**What I learned:** a bad solder joint can look exactly like a dead chip. A joint can also look fine, or survive one round of re-soldering, and still be bad. Check every joint again before giving up on a part.

## Sensor accuracy check

Checked the HC-SR04 against a tape measure using two water bottles as a flat target: a distance of **10 cm** on the tape read **10 cm** on the car's page. The page shows whole centimetres, so readings are good to about 1 cm.

This is a single-point check. Next: repeat at 20, 50 and 100 cm to see how the error changes across the range.

## Safety notes

- Hold the car's wheels off the floor for first tests, and do not hold a wheel stuck while powered.
- Keep to two motors per driver channel.
- After a run, feel the driver chip and the battery joins for heat, and let them rest if they are too hot to touch.
- Cover soldered battery joins with proper electrical tape.

## Security testing

I attacked the car's control channel myself, on my own car and my own network, to see how exposed it is. At the time the control page had **no login**, so anyone who could join the `RobotCar` network could control it directly.

**Findings (before the fix)**

1. **No authentication to drive.** Typing a plain link such as `http://192.168.4.1/cmd?c=F&s=200` moves the car. F, B, L and R all work with no app and no login.
2. **No authentication to read data.** `http://192.168.4.1/dist` returns the live sensor reading to anyone on the network.
3. **No authentication to trigger auto mode.** `http://192.168.4.1/cmd?c=A` starts self-driving from a link.
4. **Takeover.** A command from a second device or browser tab overrides whatever the car is doing, even in auto mode. The car obeys the last command it receives and never checks who sent it, so a second connection can seize or stop a car already in use.

**Why:** the only barrier was the Wi-Fi password. Once past it, every endpoint was open. The `s` value in a command sets motor speed, not distance.

### The fix

I added a shared secret key. Every `/cmd` and `/dist` request must carry the right key (`k=...`) or the car answers **403 forbidden** and does nothing. The key is **not** written into the served page: the operator types it in once and the browser remembers it, so a second device that loads the page gets an empty box and cannot drive or read anything.

### After the fix

I re-ran all four attacks on the patched car:

| Attack | Before | After |
|---|---|---|
| Drive with a plain link (`/cmd?c=F`) | car moved | **forbidden**, no movement |
| Read the sensor (`/dist`) | returned a number | **forbidden** |
| Trigger auto mode (`/cmd?c=A`) | car self-drove | **forbidden** |
| Takeover: send Stop while auto mode runs | car stopped dead | **forbidden**, car kept driving |

![Attacker link now refused](robot-car/images/14-forbidden.jpg)

**Honest limits:** plain HTTP sends the key as readable text, so a listener on the same Wi-Fi could capture it. This is a solid extra layer, not a perfect lock; the Wi-Fi password is still the main barrier and a real product would use HTTPS. The weak Wi-Fi password used during testing has since been replaced with a new one.

## Next steps

- Possible extensions: wheel encoders for closed-loop speed control, a scanning sensor, a camera on a second board.

## Repo layout

```
README.md                           this page
robot-car/
  images/                           build photos
  media/first-drive.mp4             short clip of the first drive
  media/auto-mode.mp4               clip of auto mode
  firmware/robot_web_control/
    robot_web_control.ino           the sketch
    secrets.h.example               copy to secrets.h, set a password and key
```
