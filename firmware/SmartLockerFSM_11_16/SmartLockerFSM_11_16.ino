//swapped Serial display of state to LED
#define LOCKED_PIN 2
#define UNLOCKED_PIN 4
#define SET_PASSWORD_PIN 7
#define SERVO_PIN 9
#define BUZZER_PIN 12
#define POWER_PIN 11
#define BATTERY_PIN 10
#define BATTERY_SWITCH_PIN 8
#define BRICK_WDT_COUNT 100

//EEPROM
#define PASSWORD_LENGTH 4
#define EEPROM_MAGIC_START 0
#define EEPROM_SALT_START 2
#define SALT_LENGTH 4
#define EEPROM_HASH_START (EEPROM_SALT_START + SALT_LENGTH)
#define HASH_LENGTH 32
#define MAGIC_0 0xA5
#define MAGIC_1 0x5A
#define NOISE_PIN A5

//keypad
static char previous_buttons[4] = {'\0','\0','\0','\0'}; //stores list of previous key inputs
//global function since it's used across the entire program and needs to be modified by multiple funcs
enum class LockState { LOCKED, UNLOCKED, LOCKING, UNLOCKING, SET_PASSWORD, RETURNING, LOCKOUT }; //track state build
volatile LockState state = LockState::LOCKED;
//default password written on first boot (or after an EEPROM wipe)
const char DEFAULT_PASSWORD[PASSWORD_LENGTH] = {'0','0','0','0'};

//servo
const unsigned int unlockedPulseWidth = 2500;
const unsigned int lockedPulseWidth = 1675;
const unsigned long TICKS_PER_US = F_CPU/8/1000000UL; //simplifies to 2 at 16Mhz
//                  ^^^^^^^^^^^^   ^^^^ ^^^      ^^
//                  pulses per     16MHz |         treat as unsigned long
//                  microsecond          |
//                                      prescaler

//current sensor for servo block 
#define CURRENT_PIN A1
const int unsigned long MOVE_MS = 400; //time allowed to complete move
const int unsigned long BLANK_MS = 150; //ignore the current at the beginning of the move 
const int unsigned long PERSIST_MS = 100; //time after BLANK_MS to declare over current
const int BLOCK_THRESHOLD = 28; //idle current is 7 and blocked is 52 when using AREF = 1.1 V

unsigned long move_start = 0;
unsigned long over_start = 0;
bool overActive = false; 
LockState returnState = LockState::LOCKED; //assume the Locker is locked upon set up

//power save
const unsigned long IDLE_SLEEP_AFTER_MS = 10000; //idle time at the keypad before sleeping
unsigned long lastUserActivity = 0;

//lockout
#define MAX_FAILED_ATTEMPTS 3
#define TICKS_PER_MINUTE 1875 //60 s / 32 ms WDT period
volatile uint8_t failedAttempts = 0;

//battery check 
bool batteryLow = false;
bool warningLit = false;
bool checkBatteryNow = true;

volatile bool deepSleep = false;
volatile unsigned int powerTicks = 0;

//the watchdog interrupt needs a vector even though it does no wok, else the chip resets when it fires
//^^^^^^^^^^^^^^^^^
//This is old from Kevin. This current build uses the ISR vector of the WDT to work as a timer
//Since the WDT fires every 32 ms, we can store our lockout counter here
//This is nice because this counter will still tick down during "power-save"
ISR(WDT_vect) {

  static unsigned int ticks = 0;

  if (++ticks >= TICKS_PER_MINUTE) { //if enough ticks have passed (1875 ticks is 1 minute), reset ticks

    ticks = 0;
    if (failedAttempts > 0) { failedAttempts--; } //tick down the failed attempts counter every minute

  }

  //test script for latch

  if (state == LockState::LOCKED) {
    if (++powerTicks >= 650) { deepSleep = true; powerTicks = 0; }
  } else {
    powerTicks = 0;
    deepSleep = false;
  }

 }

//initializes servo pin and timer
void setupServoTimer() {

  //set pin 9  as output pin
  pinMode(SERVO_PIN,OUTPUT);

  // Following two statements config Timer1 such that it handles a fast PWM mode
  // with 50 Hz period, non-inverting output, and a prescaler = 8
  TCCR1A = _BV(COM1A1) | _BV(WGM11); //set Timer1 to do PWM
  //       ^^^^^^^^^^^  ^^^^^^^^^^^^
  //       PWM Mode     Set Bit 1 to Wavegen mode

  TCCR1B = _BV(WGM13) | _BV(WGM12) | _BV(CS11); //Set specific Wavegen mode
  //       ^^^^^^^^^    ^^^^^^^^^^   ^^^^^^^^^
  //       Bit 13 H     Bit 12 H     prescaler = 8

  //set PWM to have 50 Hz frequency (TOP)
  ICR1 = (F_CPU / 8 / 50) - 1;
  //     ^^^^^^   ^   ^^
  //        |     |    |
  //     Timer1   |   Frequency
  //          prescaler

  //Set duty cycle of PWM (will be a % of ICR1);
  OCR1A = lockedPulseWidth * TICKS_PER_US; 

}

void setServoPulse(unsigned int us) {

  OCR1A = us * TICKS_PER_US;

}

//disconnect OC1A so signal pin sits low while Timer1 is stopped
void disableServoPWM() {

  TCCR1A &= ~_BV(COM1A1); //set OC1A to 0
  digitalWrite(SERVO_PIN,LOW);

}

//reconnect OC1A, which still holds that last pulse width it was given
void enableServoPWM() {

  TCCR1A |= _BV(COM1A1); //set OC1A to 1

}

//clear all LEDs
void clearLED() {

  digitalWrite(LOCKED_PIN,LOW);
  digitalWrite(UNLOCKED_PIN,LOW);
  digitalWrite(SET_PASSWORD_PIN,LOW);

}

//turn on given LED
void turnLED (int pin) {

  clearLED();
  digitalWrite(pin,HIGH);

}

//blink LED and pulse buzzer
void flashWrong (int pin) {

  clearLED();

  tone(BUZZER_PIN,117); //Bb 5

  digitalWrite(pin,HIGH);
  delay(100);
  digitalWrite(pin,LOW);
  delay(100);
  digitalWrite(pin,HIGH);
  delay(100);
  digitalWrite(pin,LOW);
  delay(100);
  digitalWrite(pin,HIGH);
  delay(100);
  digitalWrite(pin,LOW);
  delay(100);
  digitalWrite(pin,HIGH);
  delay(100);

  noTone(BUZZER_PIN);

}

//used to switch the raw keypad input into the corresponding keypad character
char getKeypadValue(int raw) {

  //switch statements are made in order of raw keypad voltage
  //NOT IN NUMERIC ORDER
  switch (raw) {

    //A0 1 = 945
    case 886 ... 1023:

      return '1';
      break;

    //A0 4 = 827
    case 766 ... 885:

      return '4';
      break;

    //A0 7 = 707  
    case 647 ... 765:

      return '7';
      break;

    //A0 * = 587
    case 570 ... 646:

      return '*';
      break;

    //A0 2 = 553
    case 532 ... 569:

      return '2';
      break;

    //A0 5 = 511
    case 487 ... 531:

      return '5';
      break;

    //A0 8 = 463
    case 436 ... 486:

      return '8';
      break;

    //A0 0 = 408
    case 382 ... 435:

      return '0';
      break;

    //A0 3 = 361
    case 352 ... 381:

      return '3';
      break;

    //A0 6 = 342
    case 331 ... 351:

      return '6';
      break;

    //A0 9 = 320
    case 306 ... 330:

      return '9';
      break;
    
    //A0 # = 292
    case 280 ... 305:

      return '#';
      break;

    //A0 1 = 945
    case 0 ... 279:

      return '\0';
      break;

    default:

      //do nothing if no voltage detected
      return '\0';
      break;

  }
}

//simplifies readKeypadString
bool checkIfNull(const char p[4]) {

  return p[0] == '\0' || 
         p[1] == '\0' || 
         p[2] == '\0' || 
         p[3] == '\0';

}

// Takes at most one sample per call. Returns true once previous_buttons is full.
bool pollKeypadString() {

  static char keypadValue_real = 0;
  static char keypadValue_prev_1 = 0;
  static char keypadValue_prev_2 = 0;
  static bool nullFlag = false;
  static unsigned long lastSample = 0;

  //replaces delay(1): sample at most once per millisecond
  unsigned long now = millis();
  if (now - lastSample < 1) { return false; }
  lastSample = now;

  int keypadValue_raw = analogRead(A0);

  keypadValue_prev_2 = keypadValue_prev_1;
  keypadValue_prev_1 = keypadValue_real;
  keypadValue_real = getKeypadValue(keypadValue_raw);

  if (keypadValue_real != '\0') { lastUserActivity = now; noInterrupts(); powerTicks = 0; interrupts(); } //update last activity when a button is pressed

  if ((keypadValue_prev_2 != '\0') && (keypadValue_prev_1 != '\0') && (keypadValue_real != '\0')) {

    if (nullFlag == false) {

      previous_buttons[3] = previous_buttons[2];
      previous_buttons[2] = previous_buttons[1];
      previous_buttons[1] = previous_buttons[0];
      previous_buttons[0] = keypadValue_real;

      nullFlag = true;

    }

  } else {

    nullFlag = false;

  }

  return !checkIfNull(previous_buttons);

}

//pull a four digit string from keypad
// Returns true and fills out[] when a full entry is ready; otherwise false.
bool readKeypadString(char out[PASSWORD_LENGTH]) {

  if (!pollKeypadString()) { return false; }

  for (int i = 0; i < PASSWORD_LENGTH; i++) {
    out[i] = previous_buttons[i];
  }

  clearKeypad(); //consumed, so start fresh for the next entry
  return true;

}

bool checkPassword(const char *p, const char *password) {

  return ((p[0] == password[0]) &&
          (p[1] == password[1]) &&
          (p[2] == password[2]) &&
          (p[3] == password[3]));

}

//resets keypad to \0\0\0\0
void clearKeypad() {

  previous_buttons[0] = '\0';
  previous_buttons[1] = '\0';
  previous_buttons[2] = '\0';
  previous_buttons[3] = '\0';
    
}

unsigned char readEEPROM(unsigned int address) {

  while (EECR & (1 << EEPE)) {}

  EEAR = address;
  EECR |= (1 << EERE);

  return EEDR;
}

//write one byte to EEPROM
void writeEEPROM(unsigned int address, unsigned char data) {

  //wait for previous cycle to finish
  while (EECR & (1 << EEPE)) {}

  EEAR = address;
  EECR |= (1 << EERE);

  if (EEDR == data) { return; }

  EEDR = data;

  unsigned char sreg = SREG;
  SREG &= ~(1 << 7);

  EECR |= (1 << EEMPE);
  EECR |= (1 << EEPE);

  SREG = sreg;
}

//check if new password doesn't conflict with keystrokes
bool isValidNewPassword(char* p) {

  return (p[0] != '*' && p[1] != '*' && p[2] != '*' && p[3] != '*' && p[0] != '#' && p[1] != '#' && p[2] != '#' && p[3] != '#');

}

//sounds when a correct input has occurred
void correctTone() {

  tone(BUZZER_PIN,554);
  delay(100);
  tone(BUZZER_PIN,440);
  delay(100);
  tone(BUZZER_PIN,554);
  delay(100);
  tone(BUZZER_PIN,440);
  delay(100);
  noTone(BUZZER_PIN);

}

//begin checking the current of the servo
void startCurrentSensing() {

  analogReference(INTERNAL); //1.1 V on the 328P
  for (int i = 0; i < 3; i++) { analogRead(CURRENT_PIN); } //discard settling reads

}

//stop reading current on servo
void stopCurrentSensing() {

  analogReference(DEFAULT); //back to 5 V for the keypad
  for (int i = 0; i < 3; i++) { analogRead(A0); }

}

//helps smooth noise on servo by taking average over 16 cycles
int readCurrentAvg() {

  long sum = 0;
  for (int i = 0; i < 16; i++) { sum += analogRead(CURRENT_PIN); } 
  return sum / 16;

}

//command the servo and start the move timer
void startMove(unsigned int pulseWidth) {

  setServoPulse(pulseWidth);
  move_start = millis();
  overActive = false;
  startCurrentSensing();

}

//checks if the servo has blockage by reading the current average
//
//Only checks after we've allowed the servo enough time to figure out
//if it's blocked
//
//If it is blocked (avg > threshold), return true
bool servoBlocked() {

  unsigned long now = millis();

  if (now - move_start < BLANK_MS) { overActive = false; return false; }

  if (readCurrentAvg() >= BLOCK_THRESHOLD) {

    if (!overActive) { overActive = true; over_start = now; }
    return (now - over_start) >= PERSIST_MS;

  }

  overActive = false;
  return false;

}

// WDT interrupt-only mode ~32ms. Sleep cycles allow analog-only keypad polling.
// NOTE: no external interrupt on A0, so an analog keypress cannot wake the
// CPU directly from power-down without additional hardware.
void setupWatchdog32ms() {

  uint8_t oldSREG = SREG; //save interrupt status
  noInterrupts(); //disable interrupts
  MCUSR &= ~_BV(WDRF); //clear WDT Reset Flag
  WDTCSR |= _BV(WDCE) | _BV(WDE); //set WDT Change and Resrt enable 
  WDTCSR = _BV(WDIE) | _BV(WDP0); // set WDT to Interrupt Mode with 32 ms sleep period
  SREG = oldSREG; //restore interrupts

}

//tells chip to sleep for one WDT cycle
void sleepOneWatchdogCycle() {

  ADCSRA &= ~_BV(ADEN); //turn off ADC
  uint8_t oldSREG = SREG; //save interrupt status
  noInterrupts(); //disable interrupts
  SMCR = _BV(SM1) | _BV(SE); //Power-Down mode, sleep enabled
  //interrupts are enabled immediately before SLEEP so a wake can't be missed
  //volatile so computer executes RIGHT when code is read
  asm volatile("sei\n\tsleep\n\t" ::: "memory");
  //            ^^^   ^^^^^^     
  //global interrupt  commands sleep
  SMCR = 0; //Disable Power-Down, back to normal
  SREG = oldSREG; //restore interrupts
  ADCSRA |= _BV(ADEN); //turn on WDT

}

void powerOff() {
  digitalWrite(POWER_PIN, LOW);
  while (true) { sleepOneWatchdogCycle(); }   // rail collapses almost immediately
}

//sleeps only while idle at the keypad in a stable state
void maybeSleep() {

  if (state != LockState::LOCKED && state != LockState::UNLOCKED) { return; } //return if not locked/unlocked
  if (millis() - lastUserActivity < IDLE_SLEEP_AFTER_MS) { return; } //return if not enough time to go to sleep

  clearKeypad(); //drop any half-typed entry so it can't be finished later
  clearLED(); //no lights in sleep mode
  disableServoPWM(); //Timer1 stops in power-down, don't leave the signal stuck high
  digitalWrite(BATTERY_PIN, LOW); 
  warningLit = false;

  //A0 can't wake the chip directly, so wake every ~32 ms and check it
  while (getKeypadValue(analogRead(A0)) == '\0') {
    if (deepSleep && state == LockState::LOCKED) { powerOff(); }
    sleepOneWatchdogCycle();
  }

  noInterrupts();          // fresh idle window after a wake
  powerTicks = 0;
  deepSleep = false;
  interrupts();
  
  enableServoPWM();  //resumes holding the last commanded position
  turnLED(state == LockState::LOCKED ? LOCKED_PIN : UNLOCKED_PIN); //turns on LED for locked/unlocked state
  lastUserActivity = millis(); //record when the last input occurred

}

//begin hashing algo
unsigned long ROTR(unsigned long x, unsigned char n) {

  return (x >> n) | (x << (32 - n));

}

unsigned long CH(unsigned long x, unsigned long y, unsigned long z) {

  return (x & y) ^ (~x & z);

}

unsigned long MAJ(unsigned long x, unsigned long y, unsigned long z) {

  return (x & y) ^ (x & z) ^ (y & z);

}

unsigned long SIGMA0(unsigned long x) {

  return ROTR(x,2) ^ ROTR(x,13) ^ ROTR(x,22);

}

unsigned long SIGMA1(unsigned long x) {

  return ROTR(x,6) ^ ROTR(x,11) ^ ROTR(x, 25);

}

unsigned long sigma0(unsigned long x) {

  return ROTR(x,7) ^ ROTR(x,18) ^ (x >> 3);

}

unsigned long sigma1(unsigned long x) {

  return ROTR(x,17) ^ ROTR(x,19) ^ (x >> 10);

}

//canonical constant for SHA-256 
const unsigned long K[64] = {
  0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5,
  0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
  0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3,
  0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
  0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc,
  0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
  0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7,
  0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
  0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13,
  0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
  0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3,
  0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
  0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5,
  0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
  0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
  0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
};

//canonical SHA-256 initial hash values 
const unsigned long INITIAL_HASH[8] = {
  0x6a09e667,
  0xbb67ae85,
  0x3c6ef372,
  0xa54ff53a,
  0x510e527f,
  0x9b05688c,
  0x1f83d9ab,
  0x5be0cd19
};



void SHA256(const unsigned char* input, unsigned int length, unsigned char  output[32]) {

  //init working hash
  unsigned long hash[8];

  //load in initial values
  for (int i = 0; i < 8; i++) {

    hash[i] = INITIAL_HASH[i];

  } 

  //calculate total message size for padding
  unsigned long totalLength = length + 1 + 8;

  //increase total length until we have the size neccesary for SHA-256
  while (totalLength % 64 != 0) {

    totalLength++;

  }

  //build each block of the hash
  for (unsigned long block = 0; block < totalLength; block += 64) {

    //Work in progress buffer for hashing one specific 64 byte block
    unsigned long WIP[64];

    //block off bytes for our password message, message length, and a padding byte in 0x80
    for (int i = 0; i < 64; i++) {

      unsigned long position = block + i;

      if (position < length) { //if we haven't exhuasted length of one byte, just copy over values into buffer

        WIP[i] = input[position];

      } else if (position == length) { //if we're at the end of byte, append padder

        WIP[i] = 0x80; //0b10000000

      } else if (position >= totalLength - 8) { //end of padding, append message

        unsigned long bitLength = (unsigned long)length * 8;

        int lengthPosition = position - (totalLength - 8);
        WIP[i] = (lengthPosition < 4) ? 0 : (bitLength >> ((7 - lengthPosition) * 8)) & 0xFF;

      } else {

        WIP[i] = 0; 

      }

    }

    // Convert first 16 words from bytes to a big-endian values
    for (int i = 0; i < 16; i++) {

      unsigned long word = (WIP[i * 4] << 24) | (WIP[i * 4 + 1] << 16) | (WIP[i * 4 + 2] << 8) | WIP[i * 4 + 3];
      WIP[i] = word;

    }

    //set up sigmas for 64 words
    for (int i = 16; i < 64; i++) {

      WIP[i] = sigma1(WIP[i - 2]) + WIP[i - 7] + sigma0(WIP[i - 15]) + WIP[i - 16];

    }

    // Initialize working variables
    unsigned long a = hash[0];
    unsigned long b = hash[1];
    unsigned long c = hash[2];
    unsigned long d = hash[3];
    unsigned long e = hash[4];
    unsigned long f = hash[5];
    unsigned long g = hash[6];
    unsigned long h = hash[7];

    //perform the hashing functions on our buffer
    for (int i = 0; i < 64; i++) {

      //operating functions
      unsigned long T1 = h + SIGMA1(e) + CH(e,f,g) + K[i] + WIP[i];
      unsigned long T2 = SIGMA0(a) + MAJ(a,b,c);

      //update working vars
      h = g;
      g = f;
      f = e;
      e = d + T1; 
      d = c; 
      c = b; 
      b = a;
      a = T1 + T2;

    }

    //add vars to our hash state 
    hash[0] += a;
    hash[1] += b;
    hash[2] += c;
    hash[3] += d;
    hash[4] += e;
    hash[5] += f;
    hash[6] += g;
    hash[7] += h;

  }

  //convert 64 byte buffer to the 32byte hash value
  for (int i = 0; i < 8; i++) {

    output[i * 4] = (hash[i] >> 24) & 0xFF;
    output[i * 4 + 1] = (hash[i] >> 16) & 0xFF;
    output[i * 4 + 2] = (hash[i] >> 8) & 0xFF;
    output[i * 4 + 3] = hash[i] & 0xFF;

  }

}

//4 byte salt from ADC noise and current timer value
void generateSalt(unsigned char salt[SALT_LENGTH], unsigned long extra) {

  unsigned char pool[36];
  unsigned char digest[HASH_LENGTH];

  for (int i = 0; i < 32; i++) {

    unsigned char b = 0; //buffer var for ADC noise

    for (int j = 0; j < 8; j ++) {

      b = (b << 1) | (analogRead(NOISE_PIN) & 1); //noise from ADC LSB
      
    }

    pool[i] = b ^ (unsigned char)(micros() >> 2); //extra jitter from timer
  }

  //add 4 extra chars into pool (usually timer)
  pool[32] = extra & 0xFF; 
  pool[33] = (extra >> 8) & 0xFF;
  pool[34] = (extra >> 16) & 0xFF;
  pool[35] = (extra >> 24) & 0xFF;

  SHA256(pool,sizeof(pool),digest);

  
  for (int i = 0; i < SALT_LENGTH; i++) {

    salt[i] = digest[i];

  }
}

//appends salt to password and creates hash
void hashWithSalt(const unsigned char salt[SALT_LENGTH], const char p[PASSWORD_LENGTH], unsigned char hash_out[HASH_LENGTH]) {

  unsigned char buffer[SALT_LENGTH + PASSWORD_LENGTH];

  //copy salt into buffer
  for(int i = 0; i < SALT_LENGTH; i++) {

    buffer[i] = salt[i];

  }

  //copy pw into buffer
  for(int i = 0; i < PASSWORD_LENGTH; i++) {

    buffer[SALT_LENGTH + i] = p[i];

  }

  //generate hash of combined salt and pw and write to hash out
  SHA256(buffer,sizeof(buffer),hash_out);
}

//stores a given password to EEPROM
void storePassword(const char p[PASSWORD_LENGTH], unsigned long extra) {

  //declare buffers
  unsigned char salt[SALT_LENGTH];
  unsigned char hash[HASH_LENGTH];

  generateSalt(salt, extra); //gen salt
  hashWithSalt(salt, p, hash); //gen hashed password
  writeEEPROM(EEPROM_MAGIC_START, MAGIC_0); //write MAGIC so that the system knows a PW has been written 
  writeEEPROM(EEPROM_MAGIC_START + 1, MAGIC_1);

  for (int i = 0; i < SALT_LENGTH; i++) writeEEPROM(EEPROM_SALT_START + i, salt[i]);
  for (int i = 0; i < HASH_LENGTH; i++) writeEEPROM(EEPROM_HASH_START + i, hash[i]);

}

bool passwordIsSet() {
  return readEEPROM(EEPROM_MAGIC_START) == MAGIC_0 && readEEPROM(EEPROM_MAGIC_START + 1) == MAGIC_1;
}

// Call from password-check state
bool verifyPassword(const char p[PASSWORD_LENGTH]) {

  unsigned char salt[SALT_LENGTH];
  unsigned char computed[HASH_LENGTH];

  for (int i = 0; i < SALT_LENGTH; i++) {

    salt[i] = readEEPROM(EEPROM_SALT_START + i);

  }

  hashWithSalt(salt, p, computed);

  unsigned char diff = 0;   // compare every byte, no early exit

  for (int i = 0; i < HASH_LENGTH; i++) {

    diff |= (computed[i] ^ readEEPROM(EEPROM_HASH_START + i)); //if they're the same, bit writes as 0

  }

  return diff == 0;
}
//end hashing algo 

//battery check
// A2: battery + through 1 Mohm, 100 kohm to through transistor to ground, 10 nF across 100 kohm.
// D10: warning LED with series resistor to ground. Reference is nominal 1.1 V.
// With the 11:1 divider and 1.1 V reference, 634 counts is about 7.5 V.
// Clear at 634 counts (about 6.5 V) so the warning stays steady near 7.5 V.
bool batteryWarning(bool wasLow, int reading) {
  if (wasLow) return reading < 150;
  return reading <= 140;
}

unsigned long lastBatteryCheck, lastFlash;
void serviceBattery() {

  unsigned long now = millis();

  if (warningLit && now - lastFlash >= 80) {
    digitalWrite(BATTERY_PIN, LOW); 
    warningLit = false;
    noTone(BUZZER_PIN);
  }

  if (state != LockState::LOCKED && state != LockState::UNLOCKED) return;

  if (checkBatteryNow || now - lastBatteryCheck >= 1000) {

    checkBatteryNow = false; 
    lastBatteryCheck = now;

    digitalWrite(BATTERY_SWITCH_PIN,HIGH);
    analogReference(DEFAULT); 

    analogRead(A2); 
    delay(15);
    long sum = 0;

    for (byte i = 0; i < 8; ++i) sum += analogRead(A2);

    batteryLow = batteryWarning(batteryLow, sum / 8);

    digitalWrite(BATTERY_SWITCH_PIN, LOW);
    stopCurrentSensing(); // restore 5 V keypad reference and discard settling reads

    if (batteryLow) {

      digitalWrite(BATTERY_PIN, HIGH); 
      warningLit = true; 
      lastFlash = millis();
      tone(BUZZER_PIN, 1000, 80);
      
    }
  }
}

void printHex(const unsigned char* d, int n) {
  for (int i = 0; i < n; i++) {
    if (d[i] < 16) Serial.print('0');
    Serial.print(d[i], HEX);
  }
  Serial.println();
}

// void setup() {

//   for (int i = 0; i < 3; i++) { digitalWrite(LOCKED_PIN, HIGH); delay(200); digitalWrite(LOCKED_PIN, LOW); delay(200); } //temp

//   pinMode(LOCKED_PIN,OUTPUT);
//   pinMode(UNLOCKED_PIN,OUTPUT);
//   pinMode(SET_PASSWORD_PIN,OUTPUT);
//   pinMode(BATTERY_PIN, OUTPUT);
//   pinMode(BATTERY_SWITCH_PIN, OUTPUT);
//   pinMode(BUZZER_PIN,OUTPUT);

//   digitalWrite(BATTERY_SWITCH_PIN, LOW); //divider off until a reading
//   setupServoTimer();
//   state = LockState::LOCKED;

//   //burns the default password on first startup of EEPROM
//   if (!passwordIsSet()) { storePassword(DEFAULT_PASSWORD, micros()); }

//   turnLED(LOCKED_PIN);

//   setupWatchdog32ms();
//   lastUserActivity = millis();
// }



void setup() {

  deepSleep = false;

  Serial.begin(9600);
  digitalWrite(POWER_PIN, HIGH);
  pinMode(POWER_PIN, OUTPUT);
    
  pinMode(LOCKED_PIN,OUTPUT);
  pinMode(UNLOCKED_PIN,OUTPUT);
  pinMode(SET_PASSWORD_PIN,OUTPUT);
  pinMode(BATTERY_PIN, OUTPUT);
  pinMode(BATTERY_SWITCH_PIN, OUTPUT);
  pinMode(BUZZER_PIN,OUTPUT);
  //digitalWrite(LOCKED_PIN, HIGH);        // marker 1 (chip pin 4)

  digitalWrite(BATTERY_SWITCH_PIN, LOW);
  setupServoTimer();
  state = LockState::LOCKED;
  //digitalWrite(UNLOCKED_PIN, HIGH);      // marker 2 (chip pin 6)

  if (!passwordIsSet()) { storePassword(DEFAULT_PASSWORD, micros()); }
  //digitalWrite(SET_PASSWORD_PIN, HIGH);  // marker 3 (chip pin 13)
  //delay(3000);

  turnLED(LOCKED_PIN);

  setupWatchdog32ms();
  lastUserActivity = millis();
}

//main loop and state machine
void loop() {
  
  if (deepSleep && state == LockState::LOCKED) { powerOff(); }

  switch (state) {

    case LockState::LOCKED: {

      char p[PASSWORD_LENGTH]; //password attempt

      if(!readKeypadString(p)) { break; }

      if (verifyPassword(p)) {

        failedAttempts = 0; //reset password attempt counter
        startMove(unlockedPulseWidth);
        state = LockState::UNLOCKING;
        break;

      } else {

          flashWrong(LOCKED_PIN); 
          if(failedAttempts < MAX_FAILED_ATTEMPTS) { failedAttempts++; } //increment failed attempts if wrong
          if (failedAttempts >= MAX_FAILED_ATTEMPTS) { state = LockState::LOCKOUT; } //if too many failed, go to lockout
          break;

        }
    }

    case LockState::UNLOCKING: {

      if (servoBlocked()) {

        returnState = LockState::LOCKED; //was locked before this move
        setServoPulse(lockedPulseWidth);
        move_start = millis();
        state = LockState::RETURNING;
        break;

      }

      if (millis() - move_start >= MOVE_MS) {

        stopCurrentSensing();
        turnLED(UNLOCKED_PIN);
        correctTone();
        state = LockState::UNLOCKED;
        unsigned char salt[SALT_LENGTH], hash[HASH_LENGTH];
        for (int i = 0; i < SALT_LENGTH; i++) salt[i] = readEEPROM(EEPROM_SALT_START + i);
        for (int i = 0; i < HASH_LENGTH; i++) hash[i] = readEEPROM(EEPROM_HASH_START + i);

        Serial.print("Salt: ");  printHex(salt, SALT_LENGTH);
        Serial.print("Hash: ");  printHex(hash, HASH_LENGTH);

      }

      break;

    }

    case LockState::UNLOCKED: { 

      char p[PASSWORD_LENGTH];
      if (!readKeypadString(p)) { break; } //nothing complete yet, loop() runs again

      char lockStroke[4] = {'*','*','*','*'}; //**** is lock command 
      char newPasswordStroke[4] = {'#','#','#','#'};

      if (checkPassword(p,lockStroke)) {

        startMove(lockedPulseWidth);
        state = LockState::LOCKING;
        break;

      } else if (checkPassword(p,newPasswordStroke)) {

        turnLED(SET_PASSWORD_PIN);
        state = LockState::SET_PASSWORD;
        break;

      } else {

          flashWrong(UNLOCKED_PIN);

        break;
      }
    }

    case LockState::LOCKING: {

      if (servoBlocked()) {

        returnState = LockState::UNLOCKED;      //was unlocked before this move
        setServoPulse(unlockedPulseWidth);
        move_start = millis();
        state = LockState::RETURNING;
        break;

      }

      if (millis() - move_start >= MOVE_MS) {

        stopCurrentSensing();
        turnLED(LOCKED_PIN);
        correctTone();
        state = LockState::LOCKED;

      }

      break;

    }

    case LockState::SET_PASSWORD: {

      char new_p[PASSWORD_LENGTH];
      if (!readKeypadString(new_p)) { break; } 

      if (isValidNewPassword(new_p)) {

        unsigned long extra = micros(); //timer value when entry completes feeds the salt
        storePassword(new_p, extra); //new salt + hash to EEPROM
        turnLED(UNLOCKED_PIN);
        correctTone();
        state = LockState::UNLOCKED;
        break;

      } else {

        flashWrong(SET_PASSWORD_PIN);
        break;

      }
    }

    case LockState::RETURNING: {

      if (millis() - move_start >= MOVE_MS) {

        stopCurrentSensing();
        flashWrong(returnState == LockState::LOCKED ? LOCKED_PIN : UNLOCKED_PIN);
        state = returnState;

      }
      
      break;

    }

    case LockState::LOCKOUT: {
      
      clearKeypad();
      clearLED();
      disableServoPWM(); //Timer1 stops in power-down.
      digitalWrite(BATTERY_PIN, LOW); 
      warningLit = false;

      for (unsigned long i = 0; i < BRICK_WDT_COUNT; i++) { sleepOneWatchdogCycle(); } //intentionally blocking

      enableServoPWM();
      turnLED(LOCKED_PIN);
      clearKeypad();  
      lastUserActivity = millis();
      state = LockState::LOCKED;
      break;

    }

    default:
      break;

  }

  serviceBattery(); //check state of battery
  maybeSleep(); //after updating FSM, we might want to sleep
}
