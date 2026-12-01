# Personal Smart Locker

A team project by Kevin Espinoza and Brenden Hartung using a standalone ATmega328P and an SG90 servo latch.

## Firmware

The supplied November 16 sketch implements a finite-state machine, resistor-network keypad input, EEPROM salt/hash storage, servo PWM, current-threshold recovery logic, watchdog sleep, battery monitoring, and power-latch control.

Open firmware/SmartLockerFSM_11_16/SmartLockerFSM_11_16.ino in Arduino IDE. Select Arduino Uno for the ATmega328P at 16 MHz. Match the hardware wiring and supply before uploading.

## Pin assignments

| Signal | Pin |
|---|---|
| Keypad | A0 |
| Current sense | A1 |
| Battery sense | A2 |
| Salt entropy input | A5 |
| Locked / unlocked / programming LEDs | D2 / D4 / D7 |
| Battery divider enable | D8 |
| Servo control | D9 |
| Battery indicator | D10 |
| Power latch hold | D11 |
| Buzzer | D12 |

Timer1 generates 50 Hz control pulses. Final commands are 1675 microseconds locked and 2500 microseconds unlocked. The watchdog interval is nominally 32 ms. Battery checks use the default reference, 140/150-count thresholds, and a switched 11:1 divider.

## Evidence and limitations

The source establishes implemented firmware. Hardware current calibration, physical blockage recovery, power-cutoff performance, and battery lifetime require supporting test records before being presented as validated results in this portfolio.

The four-digit password has only 10,000 numeric combinations. Salted SHA-256 and keypad lockout do not prevent offline guessing after EEPROM extraction. Several source comments describe earlier configurations; executable constants take precedence.

## Prototype photographs

The photographs show the printed enclosure, installed servo horn, door geometry, and prototype wiring. They document assembly, not measured stall recovery or battery performance.

![Printed enclosure and keypad](docs/images/enclosure-front.jpg)
![Interior servo and electronics](docs/images/interior-servo.jpg)
![Side view of the latch and door](docs/images/latch-side-view.jpg)
![Door clearance](docs/images/door-clearance.jpg)
![Alternate servo horn position](docs/images/servo-horn-position.jpg)

## Portfolio media to add

- Current wiring schematic
- Demonstration video
- Test setup and measured results with conditions

## Contributions

Kevin contributed servo-control and recovery firmware work, battery-monitor development, enclosure CAD/printing, and documentation. Brenden contributed keypad circuitry, hashing, UI integration, and power-latch development. Integration was collaborative.

Course handouts and private correspondence are excluded from this repository.


