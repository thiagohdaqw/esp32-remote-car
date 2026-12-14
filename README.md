# ESP32 remote control car

Drives a small car from a Bluetooth game controller or an Android phone. A servo steers, and a DC motor
on an H-bridge moves the car forward and backward.

## Hardware

- ESP32 board (ESP-IDF v6.1.1)
- A Bluetooth Classic gamepad: Xbox Wireless Controller (`045e:02e0`), Switch Pro
  Controller (`057e:2009`), PlayStation 4 DualShock 4 (`054c:05c4`, `054c:09cc`) or
  PlayStation 5 DualSense (`054c:0ce6`, `054c:0df2`).
  PlayStation 2 controllers have no Bluetooth and do not work.
- Steering servo, 180 degrees
- DC motor with an H-bridge such as the L298N

### Wiring

| ESP32  | Connect to                      |
|--------|---------------------------------|
| GPIO33 | H-bridge `ENA` (remove its jumper) |
| GPIO18 | H-bridge `IN1`                  |
| GPIO19 | H-bridge `IN2`                  |
| GPIO25 | Servo signal                    |
| GND    | H-bridge, servo and battery grounds |

Power the servo from 5 V, not from the ESP32's 3.3 V pin.

## Getting started

1. Set the Bluetooth address of your main controller: `idf.py menuconfig` → **Game controller**.
   It has priority; without it, another supported gamepad in pairing mode is used.
2. Build, flash and watch the serial output: `idf.py flash monitor`.
   States and input are printed only with **Debug mode** on in `menuconfig`.
   Leave the monitor with `Ctrl+]`.
3. Put the controller in pairing mode. It must not be connected to another device.
   It shakes for 2 seconds once connected.
   A GameSir T4 Pro shook only in Switch mode (on/off triggers), not in Android mode.

Try it first with the wheels off the ground.

Build only with `idf.py`. Running `cmake` or `make` in the project folder leaves
files there that break the build.

## Controls

| Input                  | Action          |
|------------------------|-----------------|
| RT                     | Drive forward   |
| LT                     | Drive backward  |
| Right stick left/right | Steer           |

Both triggers are proportional, and pressing both cancels them out. Speeding up
is ramped, while slowing down and stopping are immediate. The motors are
updated 30 times per second, only when a value changes. Every change of the
controller input is printed to the serial console in debug mode.

## Phone app

The Android app is in [`android/`](android/README.md), with its own README. It finds the car by
its Bluetooth name, pairs and drives it with two sliders.

- A connected controller has priority over the phone.
- While a phone is connected the car does not search for a controller and does not
  enter low power. A controller already paired can still connect by itself.
- One phone at a time. The car stops after 500 ms without a command.
- Without a phone connected, the car is visible to Bluetooth devices nearby, and
  any of them can pair and drive it.

## States

| State               | What happens                                                      |
|---------------------|-------------------------------------------------------------------|
| `WaitingConnection` | Looks for the controller every 10 seconds                         |
| `Connecting`        | Pairs, giving up after 30 seconds                                 |
| `Connected`         | Drives the car from the controller                                |
| `LowPower`          | After 3 minutes without a controller: servo released, deep sleep between searches |

In `LowPower` the ESP32 deep sleeps for 30 seconds, doubling up to 10 minutes,
and stays awake for 15 seconds after each sleep. A controller cannot connect while
it sleeps: **press reset to search right away**. The serial monitor is silent
during sleep. With deep sleep turned off, the ESP32 stays awake, only searching
less often, and a paired controller can connect at any time.

Without a connected controller or phone the drive motor is stopped.

## Configuration

All in `idf.py menuconfig`.

| Menu            | Setting                                | Default             |
|-----------------|----------------------------------------|---------------------|
| (top level)     | Debug mode: print states and input     | off                 |
| Game controller | Bluetooth address                      | `98:B6:EA:CF:CA:00` |
| Game controller | Use other supported controllers        | on                  |
| Game controller | Shake on connection (0 disables)       | 2000 ms             |
| Game controller | Time before low power                  | 180 s               |
| Game controller | Deep sleep in low power / time awake   | on / 15 s           |
| Game controller | First / longest wait in low power      | 30 s / 600 s        |
| Car             | Bluetooth name (also in the app)       | `ESP32 Car`         |
| Car             | Speed / forward / reverse pins         | 33 / 18 / 19        |
| Car             | Drive PWM frequency                    | 1000 Hz             |
| Car             | Drive minimum PWM                      | 30 %                |
| Car             | Acceleration ramp, 0 to full speed     | 500 ms              |
| Car             | Servo pin                              | 25                  |
| Car             | Servo pulse at full left / right       | 500 / 2500 µs       |

- Car drives the wrong way: swap the forward and reverse pins.
- Steering is mirrored: swap the left and right pulses.
- Servo buzzes at either end: bring the two pulses closer.
- Motor hums without turning: raise the minimum PWM.

`sdkconfig` is not committed. To keep a setting in the repository, add it to
`sdkconfig.defaults`. Note that defaults do not overwrite values already in your
`sdkconfig`.

## Code layout

| File (in `main/`) | Role                                              |
|-------------------|---------------------------------------------------|
| `main.c`          | Startup                                           |
| `bluetooth.c`     | Classic Bluetooth stack, search and pairing       |
| `controller.c`    | State machine                                     |
| `phone_link.c`    | Serial connection from the phone app              |
| `hid_link.c`      | HID connection to the controller                  |
| `input.c`         | Latest controller input                           |
| `rumble.c`        | Shakes the controller                             |
| `gamepad.c`       | Decodes input reports into buttons and sticks     |
| `power.c`         | Deep sleep                                        |
| `car.c`           | Maps the input to the motors, 30 times per second |
| `drive.c`         | Drive motor                                       |
| `steering.c`      | Steering servo                                    |

## Known limitations

- If the controller's battery dies or it goes out of range, the car can keep its
  last command for about 20 seconds, until the Bluetooth link times out.
- Deep sleep only powers down the ESP32. The H-bridge, servo and the board's own
  regulator and USB chip keep drawing current.
