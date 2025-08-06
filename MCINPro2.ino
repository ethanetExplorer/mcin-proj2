#include <stdlib.h>

int potentiometerVal = 0;
unsigned int timer = 0;
int mode, direction, interval, brightness;

int rows[] = { 0x01, 0x02, 0x04, 0x08, 0x10 };
int columns[] = { 0x40, 0x20 };

bool bothButtonsHeld;

void adcInit() {
  ADMUX = 0x40;   // V_ref = AVcc, ADC0
  ADCSRA = 0x87;  // Enable ADC, prescaler = 128
}

int adcRead(char num) {
  ADMUX = (ADMUX & 0xF0) | num;
  ADCSRA |= 0x40;
  while (ADCSRA & 0x40)
    ;
  return ADCL | (ADCH << 8);
}

void initTimer1() {
  TCCR1A = 0x00;
  TCCR1B = 0x0A;   // CTC mode, prescaler = 8
  OCR1A = 0x07CF;  // 1ms at 16MHz/8
  TIMSK1 = 0x02;   // Enable Timer1 Compare A Match interrupt
}

ISR(TIMER1_COMPA_vect) {
  timer++;
}

void initPWM() {
  DDRD |= (1 << DDD5) | (1 << DDD6);
  TCCR0A = (1 << WGM01) | (1 << WGM00) | (1 << COM0A1) | (1 << COM0B1);
  TCCR0B = (1 << CS01) | (1 << CS00);
}

// --- Setup ---

void setup() {
  direction = 0;
  mode = 0;
  brightness = 255;

  initPWM();
  adcInit();
  initTimer1();

  DDRB = 0xFF;

  // Enable pull-ups on PD4 and PD7
  DDRD &= ~((1 << DDD4) | (1 << DDD7));
  PORTD |= (1 << PORTD4) | (1 << PORTD7);

  Serial.begin(57600);
}

// --- Loop ---

void loop() {
  readPotentiometer();
  processButtonPress();

  if (mode == 0) rotateLEDs();
  else if (mode == 1) allOn();
  else if (mode == 2) rain();
  else if (mode == 3) dragRace();
  else mode = 0;

  if (timer >= 60000) timer = 0;
}

void readPotentiometer() {
  potentiometerVal = adcRead(5);
  interval = potentiometerVal;
}

// --- Button Debounce Logic ---

bool readButton(int num) {
  const int debounceDelay = 20;
  static unsigned long lastDebounceTime[8] = { 0 };
  static bool lastState[8] = { 1 };
  static bool stableState[8] = { 1 };
  static bool lastReturned[8] = { 1 };

  char index = (num == 0x10) ? 4 : (num == 0x80 ? 7 : -1);
  if (index == -1) return false;

  bool reading = (PIND & num) ? 1 : 0;

  if (reading != lastState[index]) {
    lastDebounceTime[index] = timer;
  }

  if ((timer - lastDebounceTime[index]) > debounceDelay) {
    if (reading != stableState[index]) {
      stableState[index] = reading;
    }
  }

  lastState[index] = reading;

  if (stableState[index] == 1 && lastReturned[index] == 0) {
    lastReturned[index] = 1;
    return true;
  }

  lastReturned[index] = stableState[index];
  return false;
}

void processButtonPress() {
  static unsigned long holdStartTime = 0;

  bool pb4Pressed = readButton(0x10);
  bool pb7Pressed = readButton(0x80);

  if (pb7Pressed && !pb4Pressed && mode != 3) increaseBrightness();
  else if (pb4Pressed && !pb7Pressed && mode != 3) toggleDirection();

  bool pb4Held = !(PIND & 0x10);
  bool pb7Held = !(PIND & 0x80);

  if (!pb4Held && !pb7Held) {
    if (!bothButtonsHeld) {
      holdStartTime = timer;
      bothButtonsHeld = true;
    } else if ((timer - holdStartTime) >= 1000) {
      changeMode();
      bothButtonsHeld = false;
    }
  } else {
    bothButtonsHeld = false;
  }
}

void increaseBrightness() {
  brightness += 25;
  if (brightness >= 250) brightness = 0;
}

void toggleDirection() {
  direction = !direction;
}

void changeMode() {
  mode = (mode + 1) % 4;
}

// --- Mode 1: All On ---

void allOn() {
  static unsigned int start = 0;
  unsigned int elapsed = timer - start;
  if (elapsed >= 10) {
    start = timer;
    elapsed = 0;
  }

  if (elapsed < ((interval / 4 * 10) / 255)) {
    PORTB = 0x1F;
  } else {
    PORTB = 0x00;
  }

  setPortD(0x60, brightness);
}

// --- Mode 0: Rotate LEDs ---

void rotateLEDs() {
  initPWM();
  int arr[8][2] = {
    { rows[0], columns[0] },
    { rows[1], columns[0] },
    { rows[2], columns[0] },
    { rows[3], columns[0] },
    { rows[3], columns[1] },
    { rows[2], columns[1] },
    { rows[1], columns[1] },
    { rows[0], columns[1] }
  };

  static int index = 0;
  static int lastUpdatedTime = 0;

  if (timer - lastUpdatedTime >= interval) {
    lastUpdatedTime = timer;

    // Turn off all LEDs before lighting the next one
    PORTB = 0;
    setPortD(0, 0);

    // Set the new row and column based on direction
    int effectiveIndex = direction ? index : 7 - index;
    PORTB = arr[effectiveIndex][0];
    setPortD(arr[effectiveIndex][1], brightness);

    index = (index + 1) % 8;  // Advance index in circular fashion
  }
}

// --- Mode 2: Rain ---

void rain() {
  setPortD(0x60, brightness);
  static int indexB = 0;
  static int lastUpdated = 0;

  if (timer - lastUpdated >= interval) {
    lastUpdated = timer;
    PORTB = rows[indexB];
    indexB = (direction == 0) ? (indexB + 4) % 5 : (indexB + 1) % 5;
  }
}

// --- Mode 3: Drag Race ---

int playerACount = 0, playerBCount = 0;
int playerAScore = 0, playerBScore = 0;
bool raceOver = false;

bool lastPB4 = false, lastPB7 = false;

void dragRace() {
  bool currentPB4 = !(PIND & 0x10);
  bool currentPB7 = !(PIND & 0x80);

  if (currentPB4 && !lastPB4 && !raceOver) playerACount++;
  if (currentPB7 && !lastPB7 && !raceOver) playerBCount++;

  if (raceOver && (!currentPB4 && !currentPB7)) {
    Serial.println("Restarting race...");
    playerAScore = 0;
    playerBScore = 0;
    playerACount = 0;
    playerBCount = 0;
    raceOver = false;
  }

  lastPB4 = currentPB4;
  lastPB7 = currentPB7;

  playerAScore = getScore(playerACount);
  playerBScore = getScore(playerBCount);

  if (!raceOver && (playerAScore >= 5 || playerBScore >= 5)) {
    raceOver = true;
  }

  updateRaceDisplay();
}

int getScore(int count) {
  if (count >= 32) return 5;
  if (count >= 24) return 4;
  if (count >= 16) return 3;
  if (count >= 8) return 2;
  if (count >= 4) return 1;
  return 0;
}

void updateRaceDisplay() {
  const int scoreMasks[] = { 0x00, 0x01, 0x03, 0x07, 0x0F, 0x1F };
  PORTD &= ~0x60;
  PORTB &= ~0x1F;

  if (raceOver) {
    static unsigned long lastFlash = 0;
    static bool flashState = true;
    const int flashDelay = 200;

    if (timer - lastFlash > flashDelay) {
      lastFlash = timer;
      flashState = !flashState;
    }

    PORTB = scoreMasks[5];
    int col = (playerAScore >= 5) ? columns[0] : columns[1];
    setPortD(col, flashState ? brightness : 0);
    return;
  }

  static int colIdx = 0;
  static unsigned long lastSwitch = 0;
  const int displayDelay = 2;

  if (timer - lastSwitch >= displayDelay) {
    lastSwitch = timer;
    colIdx = !colIdx;

    PORTB = scoreMasks[colIdx == 0 ? playerAScore : playerBScore];
    setPortD(columns[colIdx], brightness);
  }
}

void setPortD(int columnPortD, int brightness) {
  OCR0A = 255;  // Controls PD6
  OCR0B = 255;  // Controls PD5

  if (columnPortD & 0x40) {  
    OCR0A = brightness;
  }
  if (columnPortD & 0x20) { 
    OCR0B = brightness;
  }
}
