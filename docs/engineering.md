# Smart Locker engineering notes

## Signal flow and pin assignments

```mermaid
flowchart LR
  K["Resistor-ladder keypad"] -->|"ADC0 · A0"| MCU["ATmega328P · 16 MHz"]
  C["Servo current-sense path"] -->|"ADC1 · A1"| MCU
  B["Battery · switched divider"] -->|"ADC2 · A2"| MCU
  MCU -->|"D8 · divider enable"| B
  MCU -->|"OC1A · D9 · 50 Hz"| S["SG90 and latch"]
  MCU -->|"D11 · hold"| P["Power latch"]
  MCU -->|"D2/D4/D7/D10 and D12"| UI["Status LEDs and buzzer"]
```

A5 supplies a noise input to the salt generator. D2 indicates locked, D4 unlocked, D7 programming, D10 battery warning, and D12 drives buzzer feedback. The signal diagram follows the integrated sketch. Physical circuit revision and component tolerances belong in the as-built schematic.

## State machine

```mermaid
stateDiagram-v2
    [*] --> Locked
    Locked --> Unlocking: Valid PIN
    Locked --> Lockout: Third failed attempt
    Lockout --> Locked: 100 watchdog sleep cycles
    Unlocking --> Unlocked: 400 ms elapsed
    Unlocking --> Returning: Persistent over-threshold sample
    Unlocked --> Locking: Four asterisks
    Unlocked --> SetPassword: Four number signs
    SetPassword --> Unlocked: Valid new PIN stored
    Locking --> Locked: 400 ms elapsed
    Locking --> Returning: Persistent over-threshold sample
    Returning --> Locked: Abort unlock and wait 400 ms
    Returning --> Unlocked: Abort lock and wait 400 ms
```

The retry counter resets on successful authentication. The lockout path itself leaves the count unchanged. Invalid new PINs leave the machine in password programming. Power-latch release is a separate path from the seven FSM states.

## Execution flow

```mermaid
flowchart TD
    A["Boot · hold power, initialize Timer1 and EEPROM, enable WDT"] --> B{"Locked with cutoff flag?"}
    B -->|Yes| C["Deassert D11 and sleep"]
    B -->|No| D["Service current FSM state"]
    D --> E["Service battery check in stable states"]
    E --> F{"Locked or unlocked and keypad idle ≥ 10 s?"}
    F -->|No| B
    F -->|Yes| G["Disable PWM and indicators · poll A0 between WDT wakeups"]
    G -->|"Key detected · restore PWM"| B
    G -->|"Cutoff requested while locked"| C
```

## Peripheral decisions

| Mechanism | Implementation |
| --- | --- |
| Keypad sampling | ADC ranges map ladder voltage to symbols. The poller runs at most once per millisecond and accepts a press after three consecutive non-null samples. It gates repeated entries and does not require all three decoded values to match. |
| EEPROM | AVR register-level reads and writes store two marker bytes, four salt bytes, and a 32-byte SHA-256 verifier. First boot initializes a default PIN. The update is sequential and power interruption can leave an inconsistent record. |
| Timer1 | Fast PWM mode 14 with ICR1 as TOP. The sketch sets `ICR1 = (F_CPU / 8 / 50) - 1` and `OCR1A = us * TICKS_PER_US`. At 16 MHz the compare counts are 3,350 and 5,000. Hardware timing keeps the PWM independent of keypad polling. |
| Battery | A2 uses the default ADC reference. The code enables the divider, allows 15 ms to settle, and averages eight conversions. It enters warning at ≤140 counts and clears at ≥150. With a nominal 5 V reference and an 11:1 divider, those thresholds estimate 7.53 V and 8.06 V. Confirm the divider gain and actual reference on the bench. |
| Watchdog | Interrupt-only nominal 32 ms. The sketch disables ADC during power-down, wakes periodically, and polls the analog keypad between sleeps. After 10 s of stable-state idle it disables PWM and indicator outputs before sleeping. The ISR can request power cutoff while locked. |
| Motion fault | A1 uses the internal nominal 1.1 V reference after settling reads. A 16-sample average is compared against 28 ADC counts after 150 ms of blanking. The return command requires the threshold to remain met for 100 ms. The 400 ms return uses elapsed time as its completion condition. |

## Validation matrix

| Bench check | Record |
| --- | --- |
| Keypad and persistence | Decode each key, hold and release keys, exercise failed attempts, change the PIN, and power-cycle. Record accepted sequences and lockout timing. |
| Servo waveform | Scope D9 at both endpoints and at idle entry and wake. Record frame frequency, pulse width, and rail sag. |
| Battery warning | Sweep a current-limited supply in both directions with a DMM across the battery input. Record ADC counts, threshold crossings, and divider polarity. |
| Sleep and latch cutoff | Measure supply current during awake, periodic polling, and cutoff; record wake latency and whether the supply rail collapses. |
| Current-triggered return | Calibrate the analog path, capture normal and constrained movement traces on a guarded fixture, and record whether the physical latch reaches the intended return position. |

The current threshold is an ADC count and the documented photographs establish assembly. Measured current, power savings, and fault-recovery success rates require retained bench data.
