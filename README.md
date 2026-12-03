# Smart Locker · Low-Power Embedded Control System

A standalone ATmega328P controls an SG90 servo latch from a resistor-ladder keypad. The team integrated four-digit authentication, EEPROM persistence, Timer1 PWM, a switched battery-sense divider, and watchdog-driven idle polling into a printed enclosure.

**Prototype evidence.** The public sketch implements the control paths and the photographs show the assembled hardware. Threshold calibration, measured sleep current, and physical blockage recovery remain open bench tests.

**Contributions.** Kevin Espinoza contributed servo-control and recovery firmware, battery-monitor development, enclosure CAD and printing, and documentation. Brenden Hartung contributed keypad circuitry, hashing, UI integration, and power-latch development. System integration was collaborative.

![Smart Locker prototype with keypad installed](docs/images/enclosure-front.jpg)

[Interior servo and wiring](docs/images/interior-servo.jpg) · [Latch side view](docs/images/latch-side-view.jpg) · [Door clearance](docs/images/door-clearance.jpg) · [Servo horn position](docs/images/servo-horn-position.jpg)

## Firmware and hardware

- [Integrated November 16 AVR sketch](firmware/SmartLockerFSM_11_16/SmartLockerFSM_11_16.ino)
- [Engineering notes](docs/engineering.md) cover signal flow, pin assignments, state transitions, timer math, fault behavior, power management, and a bench test matrix.

At 16 MHz with prescaler 8, Timer1 counts at 2 MHz. A TOP of 39,999 gives a 20 ms frame (50 Hz). OC1A commands nominal 1,675 µs locked and 2,500 µs unlocked pulses. The move window is 400 ms. Current-threshold recovery commands the previous latch position and returns the state machine after another timed window.

## Build and review

Open `firmware/SmartLockerFSM_11_16/SmartLockerFSM_11_16.ino` in the Arduino IDE with Arduino AVR Boards installed. Select Arduino Uno for the 16 MHz ATmega328P build target, then choose **Verify**. CLI equivalent from the repository root:

```sh
arduino-cli compile --fqbn arduino:avr:uno firmware/SmartLockerFSM_11_16
```

Arduino Uno compile check passed. The compiler reported 10,742 bytes of flash and 558 bytes of statically allocated SRAM.

Verify the standalone chip clock, wiring, reference voltages, servo supply, and pulse endpoints before flashing or coupling the latch. The four-digit credential search space is small and the lab sketch prints verifier bytes after an unlock. The design is a course prototype.
