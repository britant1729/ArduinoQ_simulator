// Arduino Uno state-vector quantum circuit simulator (2 to 7 qubits)
//
// Revised firmware. Changes from the earlier release:
//   * T gate fixed: T = diag(1, e^{i*pi/4}). The old code used pi/8.
//   * CCZ is now applied directly (one pass over the state, exact).
//     The textbook decomposition (6 CNOT + 7 T/T-dagger) is kept as the
//     CCZD command so students can compare the two. The old decomposition
//     was not equal to CCZ (it mapped |111> to |101>).
//   * CCX (Toffoli) added as its own command.
//   * Measurement no longer allocates a 2^n float array on the stack
//     (saves 512 bytes at 7 qubits), never returns a zero-probability
//     outcome, and supports up to 10000 shots with 16-bit counters.
//   * Optional collapse after a button-press measurement (COLLAPSE 1).
//   * Serial parser uses a fixed 40-byte buffer instead of String objects:
//     no heap use, no fragmentation, no 1 s readStringUntil() timeout.
//   * LED pin array has one entry per qubit; display code only drives
//     LEDs that exist.
//   * Single-qubit gates loop over 2^(n-1) index pairs directly instead of
//     scanning 2^n indices and skipping half; diagonal gates touch only
//     the amplitudes they change.
//   * Each gate command reports its execution time in microseconds, and
//     NORM reports the largest normalisation drift seen, so the timing and
//     stability numbers in the paper can be measured directly.

#include <math.h>
#include <avr/pgmspace.h>

// ---------------- Configuration ----------------
#define NUM_QUBITS 7                  // 2..7 on an Uno
#define NUM_STATES (1 << NUM_QUBITS)
static_assert(NUM_QUBITS >= 2 && NUM_QUBITS <= 7, "Uno RAM supports 2..7 qubits");

// One LED per qubit, index i = qubit i (pin 4 is the button)
const byte LED_PINS[] = {2, 3, 5, 6, 7, 8, 9};
const byte NUM_LEDS = sizeof(LED_PINS) / sizeof(LED_PINS[0]);
const byte BUTTON_PIN = 4;

#define LINE_MAX 40
#define MAX_SHOTS 10000
#define NORM_TOL 1e-5

// ---------------- State ----------------
float state_r[NUM_STATES];            // real parts
float state_i[NUM_STATES];            // imaginary parts

char line[LINE_MAX];
byte lineLen = 0;
bool lineOverflow = false;

bool lastButton = HIGH;
bool autoPrint = true;
bool collapseOnButton = false;
float maxNormDrift = 0;

const float INVSQRT2 PROGMEM = 0.70710678f;

void resetState();

// ---------------- Setup ----------------
void printHelp() {
  Serial.println(F("Gates:   H X Y Z S SDG T TDG q | RX RY RZ angle q"));
  Serial.println(F("         CNOT c t | CZ a b | SWAP a b | CCZ a b c | CCZD a b c | CCX c0 c1 t"));
  Serial.println(F("Other:   BELL a b | RESET | MEASURE n | STATE | NORM"));
  Serial.println(F("         SEED n | AUTO 0/1 | COLLAPSE 0/1 | HELP"));
}

void setup() {
  Serial.begin(115200);
  for (byte i = 0; i < NUM_LEDS; i++) {
    pinMode(LED_PINS[i], OUTPUT);
    digitalWrite(LED_PINS[i], LOW);
  }
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  randomSeed(analogRead(A0));         // floating pin; use SEED n for repeatable runs

  Serial.print(F("\nQuantum simulator: "));
  Serial.print(NUM_QUBITS);
  Serial.print(F(" qubits, "));
  Serial.print(NUM_STATES);
  Serial.println(F(" amplitudes"));
  printHelp();
  resetState();
}

void resetState() {
  for (int i = 0; i < NUM_STATES; i++) {
    state_r[i] = 0;
    state_i[i] = 0;
  }
  state_r[0] = 1;
  maxNormDrift = 0;
}

// ---------------- Normalisation ----------------
void checkNorm() {
  float n = 0;
  for (int i = 0; i < NUM_STATES; i++)
    n += state_r[i] * state_r[i] + state_i[i] * state_i[i];
  float drift = fabs(n - 1.0f);
  if (drift > maxNormDrift) maxNormDrift = drift;
  if (drift > NORM_TOL) {
    float k = 1.0f / sqrt(n);
    for (int i = 0; i < NUM_STATES; i++) {
      state_r[i] *= k;
      state_i[i] *= k;
    }
  }
}

// ---------------- Single-qubit gates ----------------
// Index of the k-th basis state whose bit q is 0 (k = 0 .. 2^(n-1)-1).
inline int pairIndex(int k, byte q) {
  int low = k & ((1 << q) - 1);
  return ((k >> q) << (q + 1)) | low;
}

// General 2x2 unitary U = (ur + i*ui) applied to qubit q.
void apply1(byte q, const float ur[4], const float ui[4]) {
  int m = 1 << q;
  for (int k = 0; k < NUM_STATES / 2; k++) {
    int a = pairIndex(k, q), b = a | m;
    float ar = state_r[a], ai = state_i[a];
    float br = state_r[b], bi = state_i[b];
    state_r[a] = ur[0] * ar - ui[0] * ai + ur[1] * br - ui[1] * bi;
    state_i[a] = ur[0] * ai + ui[0] * ar + ur[1] * bi + ui[1] * br;
    state_r[b] = ur[2] * ar - ui[2] * ai + ur[3] * br - ui[3] * bi;
    state_i[b] = ur[2] * ai + ui[2] * ar + ur[3] * bi + ui[3] * br;
  }
}

// diag(1, c + i*s): only amplitudes with bit q = 1 change.
void applyPhase(byte q, float c, float s) {
  int m = 1 << q;
  for (int k = 0; k < NUM_STATES / 2; k++) {
    int b = pairIndex(k, q) | m;
    float r = state_r[b], im = state_i[b];
    state_r[b] = c * r - s * im;
    state_i[b] = s * r + c * im;
  }
}

void swapAmp(int a, int b) {
  float t = state_r[a]; state_r[a] = state_r[b]; state_r[b] = t;
  t = state_i[a];       state_i[a] = state_i[b]; state_i[b] = t;
}

void applyX(byte q) {
  int m = 1 << q;
  for (int k = 0; k < NUM_STATES / 2; k++) {
    int a = pairIndex(k, q);
    swapAmp(a, a | m);
  }
}

void applyH(byte q) {
  float h = pgm_read_float(&INVSQRT2);
  const float ur[4] = {h, h, h, -h}, ui[4] = {0, 0, 0, 0};
  apply1(q, ur, ui);
}

void applyY(byte q) {
  const float ur[4] = {0, 0, 0, 0}, ui[4] = {0, -1, 1, 0};
  apply1(q, ur, ui);
}

void applyZ(byte q)   { applyPhase(q, -1, 0); }
void applyS(byte q)   { applyPhase(q, 0, 1); }
void applySdg(byte q) { applyPhase(q, 0, -1); }
void applyT(byte q)   { float h = pgm_read_float(&INVSQRT2); applyPhase(q, h, h); }
void applyTdg(byte q) { float h = pgm_read_float(&INVSQRT2); applyPhase(q, h, -h); }

// Rotation conventions match Qiskit: R(theta) = exp(-i theta P / 2)
void applyRX(byte q, float th) {
  float c = cos(th / 2), s = sin(th / 2);
  const float ur[4] = {c, 0, 0, c}, ui[4] = {0, -s, -s, 0};
  apply1(q, ur, ui);
}
void applyRY(byte q, float th) {
  float c = cos(th / 2), s = sin(th / 2);
  const float ur[4] = {c, -s, s, c}, ui[4] = {0, 0, 0, 0};
  apply1(q, ur, ui);
}
void applyRZ(byte q, float th) {
  float c = cos(th / 2), s = sin(th / 2);
  const float ur[4] = {c, 0, 0, c}, ui[4] = {-s, 0, 0, s};
  apply1(q, ur, ui);
}

// ---------------- Multi-qubit gates ----------------
void applyCNOT(byte c, byte t) {
  int cm = 1 << c, tm = 1 << t;
  for (int i = 0; i < NUM_STATES; i++)
    if ((i & cm) && !(i & tm)) swapAmp(i, i | tm);
}

void applyCZ(byte a, byte b) {
  int m = (1 << a) | (1 << b);
  for (int i = 0; i < NUM_STATES; i++)
    if ((i & m) == m) { state_r[i] = -state_r[i]; state_i[i] = -state_i[i]; }
}

void applySWAP(byte a, byte b) {
  int am = 1 << a, bm = 1 << b;
  for (int i = 0; i < NUM_STATES; i++)
    if ((i & am) && !(i & bm)) swapAmp(i, i ^ am ^ bm);
}

// Direct CCZ: phase flip on every basis state with bits a, b, c all set.
void applyCCZ(byte a, byte b, byte c) {
  int m = (1 << a) | (1 << b) | (1 << c);
  for (int i = 0; i < NUM_STATES; i++)
    if ((i & m) == m) { state_r[i] = -state_r[i]; state_i[i] = -state_i[i]; }
}

// Toffoli: flip t when both controls are set.
void applyCCX(byte c0, byte c1, byte t) {
  int cm = (1 << c0) | (1 << c1), tm = 1 << t;
  for (int i = 0; i < NUM_STATES; i++)
    if ((i & cm) == cm && !(i & tm)) swapAmp(i, i | tm);
}

// Textbook CCZ from CNOT and T/T-dagger (Nielsen & Chuang, Fig. 4.9
// without the two Hadamards): 6 CNOT + 7 T/T-dagger. Kept for teaching.
void applyCCZdecomposed(byte a, byte b, byte c) {
  applyCNOT(b, c); applyTdg(c);
  applyCNOT(a, c); applyT(c);
  applyCNOT(b, c); applyTdg(c);
  applyCNOT(a, c);
  applyT(b); applyT(c);
  applyCNOT(a, b); applyT(a); applyTdg(b);
  applyCNOT(a, b);
}

// ---------------- Measurement ----------------
inline float prob(int i) { return state_r[i] * state_r[i] + state_i[i] * state_i[i]; }

// Born-rule sample without a temporary probability array.
byte measureState() {
  float total = 0;
  for (int i = 0; i < NUM_STATES; i++) total += prob(i);
  float r = (random(16777216L) / 16777216.0f) * total;   // r in [0, total)
  float cum = 0;
  int last = 0;
  for (int i = 0; i < NUM_STATES; i++) {
    float p = prob(i);
    if (p <= 0) continue;              // never return an impossible outcome
    cum += p;
    last = i;
    if (r < cum) return i;
  }
  return last;                         // rounding fallback
}

// Project onto basis state k, keeping its phase.
void collapseTo(byte k) {
  float mag = sqrt(prob(k));
  float r = state_r[k] / mag, im = state_i[k] / mag;
  for (int i = 0; i < NUM_STATES; i++) { state_r[i] = 0; state_i[i] = 0; }
  state_r[k] = r;
  state_i[k] = im;
}

void printBits(int v) {
  for (byte b = NUM_QUBITS; b-- > 0; ) Serial.print((v >> b) & 1);
}

void displayResult(byte result) {
  byte n = NUM_QUBITS < NUM_LEDS ? NUM_QUBITS : NUM_LEDS;
  for (byte i = 0; i < n; i++)
    digitalWrite(LED_PINS[i], (result >> i) & 1);  // LED i shows qubit i
}

void ledsOff() {
  for (byte i = 0; i < NUM_LEDS; i++) digitalWrite(LED_PINS[i], LOW);
}

void singleShot() {
  byte result = measureState();
  displayResult(result);
  Serial.print(F("Measured |"));
  printBits(result);
  Serial.println(F(">"));
  if (collapseOnButton) {
    collapseTo(result);
    Serial.println(F("State collapsed"));
  }
}

void runMeasurements(uint16_t shots) {
  if (shots == 0) shots = 10;
  if (shots > MAX_SHOTS) shots = MAX_SHOTS;
  bool animate = shots <= 20;          // flash LEDs only for short runs
  uint16_t counts[NUM_STATES];         // on the stack only while measuring
  for (int i = 0; i < NUM_STATES; i++) counts[i] = 0;

  byte result = 0;
  for (uint16_t s = 0; s < shots; s++) {
    result = measureState();
    counts[result]++;
    if (animate) { displayResult(result); delay(300); ledsOff(); delay(100); }
  }
  displayResult(result);               // leave the last outcome on the LEDs

  Serial.print(shots);
  Serial.println(F(" shots:"));
  for (int i = 0; i < NUM_STATES; i++) {
    if (counts[i] == 0) continue;
    Serial.print(F("  |"));
    printBits(i);
    Serial.print(F(">: "));
    Serial.print(counts[i]);
    Serial.print(F("  ("));
    Serial.print(100.0f * counts[i] / shots, 1);
    Serial.println(F("%)"));
  }
}

void printState() {
  Serial.println(F("State:"));
  for (int i = 0; i < NUM_STATES; i++) {
    if (fabs(state_r[i]) < 1e-4 && fabs(state_i[i]) < 1e-4) continue;
    Serial.print(F("  |"));
    printBits(i);
    Serial.print(F(">: "));
    Serial.print(state_r[i], 6);
    Serial.print(state_i[i] < 0 ? '-' : '+');
    Serial.print(fabs(state_i[i]), 6);
    Serial.println('i');
  }
}

// ---------------- Command parser ----------------
void execute(char *s);
// Reads characters as they arrive into a fixed buffer; a full line is
// executed when '\n' is seen. Never blocks, never touches the heap.
void pollSerial() {
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\r') continue;
    if (c != '\n') {
      if (lineLen < LINE_MAX - 1) line[lineLen++] = c;
      else lineOverflow = true;
      continue;
    }
    line[lineLen] = '\0';
    if (lineOverflow) Serial.println(F("Error: line too long"));
    else if (lineLen > 0) execute(line);
    lineLen = 0;
    lineOverflow = false;
  }
}

bool isCmd(const char *cmd, const char *name_P) { return strcmp_P(cmd, name_P) == 0; }

// Returns true if all n qubit indices are in range and distinct.
bool validQubits(const int *q, byte n) {
  for (byte i = 0; i < n; i++) {
    if (q[i] < 0 || q[i] >= NUM_QUBITS) return false;
    for (byte j = 0; j < i; j++) if (q[i] == q[j]) return false;
  }
  return true;
}

void execute(char *s) {
  char *cmd = strtok(s, " \t");
  if (!cmd) return;
  strupr(cmd);

  char *tok[3];
  byte n = 0;
  while (n < 3 && (tok[n] = strtok(NULL, " \t")) != NULL) n++;

  int q[3] = {-1, -1, -1};
  for (byte i = 0; i < n; i++) q[i] = atoi(tok[i]);

  unsigned long t0 = micros();
  bool gate = true;

  // single-qubit, fixed gates: NAME q
  if (n == 1 && validQubits(q, 1) && (isCmd(cmd, PSTR("H")) || isCmd(cmd, PSTR("X")) ||
      isCmd(cmd, PSTR("Y")) || isCmd(cmd, PSTR("Z")) || isCmd(cmd, PSTR("S")) ||
      isCmd(cmd, PSTR("SDG")) || isCmd(cmd, PSTR("T")) || isCmd(cmd, PSTR("TDG")))) {
    byte a = q[0];
    if      (isCmd(cmd, PSTR("H")))   applyH(a);
    else if (isCmd(cmd, PSTR("X")))   applyX(a);
    else if (isCmd(cmd, PSTR("Y")))   applyY(a);
    else if (isCmd(cmd, PSTR("Z")))   applyZ(a);
    else if (isCmd(cmd, PSTR("S")))   applyS(a);
    else if (isCmd(cmd, PSTR("SDG"))) applySdg(a);
    else if (isCmd(cmd, PSTR("T")))   applyT(a);
    else                              applyTdg(a);
  }
  // rotations: NAME angle q  (angle in radians)
  else if (n == 2 && (isCmd(cmd, PSTR("RX")) || isCmd(cmd, PSTR("RY")) || isCmd(cmd, PSTR("RZ")))) {
    int qq = q[1];
    if (!validQubits(&qq, 1)) { Serial.println(F("Error: qubit out of range")); return; }
    float th = atof(tok[0]);
    if      (isCmd(cmd, PSTR("RX"))) applyRX(qq, th);
    else if (isCmd(cmd, PSTR("RY"))) applyRY(qq, th);
    else                             applyRZ(qq, th);
  }
  else if (n == 2 && validQubits(q, 2) && (isCmd(cmd, PSTR("CNOT")) || isCmd(cmd, PSTR("CX")))) applyCNOT(q[0], q[1]);
  else if (n == 2 && validQubits(q, 2) && isCmd(cmd, PSTR("CZ")))   applyCZ(q[0], q[1]);
  else if (n == 2 && validQubits(q, 2) && isCmd(cmd, PSTR("SWAP"))) applySWAP(q[0], q[1]);
  else if (n == 3 && validQubits(q, 3) && isCmd(cmd, PSTR("CCZ")))  applyCCZ(q[0], q[1], q[2]);
  else if (n == 3 && validQubits(q, 3) && isCmd(cmd, PSTR("CCZD"))) applyCCZdecomposed(q[0], q[1], q[2]);
  else if (n == 3 && validQubits(q, 3) && (isCmd(cmd, PSTR("CCX")) || isCmd(cmd, PSTR("TOFFOLI"))))
    applyCCX(q[0], q[1], q[2]);
  else if (n == 2 && validQubits(q, 2) && isCmd(cmd, PSTR("BELL"))) {
    resetState(); applyH(q[0]); applyCNOT(q[0], q[1]);
  }
  else {
    gate = false;
    if      (isCmd(cmd, PSTR("RESET")))   { resetState(); ledsOff(); Serial.println(F("Reset to |0...0>")); }
    else if (isCmd(cmd, PSTR("MEASURE"))) {
      long shots = n ? atol(tok[0]) : 10;
      runMeasurements(shots < 1 ? 10 : (shots > MAX_SHOTS ? MAX_SHOTS : shots));
    }
    else if (isCmd(cmd, PSTR("STATE")))   printState();
    else if (isCmd(cmd, PSTR("NORM")))    { Serial.print(F("Max |norm-1| so far: ")); Serial.println(maxNormDrift, 8); }
    else if (isCmd(cmd, PSTR("SEED")) && n == 1)     { randomSeed(atol(tok[0])); Serial.println(F("Seed set")); }
    else if (isCmd(cmd, PSTR("AUTO")) && n == 1)     autoPrint = q[0] != 0;
    else if (isCmd(cmd, PSTR("COLLAPSE")) && n == 1) collapseOnButton = q[0] != 0;
    else if (isCmd(cmd, PSTR("HELP")))    printHelp();
    else { Serial.print(F("Error: bad command or arguments: ")); Serial.println(cmd); }
    return;
  }

  if (gate) {
    unsigned long dt = micros() - t0;   // gate time only, before norm check and printing
    checkNorm();
    Serial.print(cmd);
    Serial.print(F(" done in "));
    Serial.print(dt);
    Serial.println(F(" us"));
    if (autoPrint) printState();
  }
}

// ---------------- Main loop ----------------
void loop() {
  bool b = digitalRead(BUTTON_PIN);
  if (b == LOW && lastButton == HIGH) {
    delay(30);                          // debounce
    if (digitalRead(BUTTON_PIN) == LOW) singleShot();
  }
  lastButton = b;
  pollSerial();
}
