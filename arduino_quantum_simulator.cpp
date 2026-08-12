// Arduino N-Qubit Quantum Circuit Simulator - Bitwise Scaling Algorithm
// Optimized to support 2–6 qubits in 2KB RAM by dynamically pairing states via bitwise operations
// UNIVERSAL GATE SET: H, T, CNOT, CZ, SWAP + CCZ (Toffoli) via decomposition

#include <math.h>
#include <avr/pgmspace.h>

// Configuration: adjust NUM_QUBITS to scale (2–6 recommended)
#define NUM_QUBITS 7
#define NUM_STATES (1 << NUM_QUBITS)  // 2^NUM_QUBITS

// LED and button pins (adjust pin numbers to available Arduino pins)
#define LED_QUBIT0 2
#define LED_QUBIT1 3
#define LED_QUBIT2 5
#define LED_QUBIT3 6
#define LED_QUBIT4 7
#define LED_QUBIT5 8
#define BUTTON_PIN 4

// Array of LED pins for easier indexing
const byte LED_PINS[] = {LED_QUBIT0, LED_QUBIT1, LED_QUBIT2, LED_QUBIT3, LED_QUBIT4, LED_QUBIT5};

// State vector: state_r[i] + i*state_i[i] for basis state i
float state_r[NUM_STATES];
float state_i[NUM_STATES];

// Measurement results
byte measurements[NUM_STATES];
bool lastButtonState = HIGH;

// Constants in PROGMEM
const float INVSQRT2 PROGMEM = 0.7071067812;
const float COS_PI_8 PROGMEM = 0.9238795325;   // cos(π/8) for T gate
const float SIN_PI_8 PROGMEM = 0.3826834324;   // sin(π/8) for T gate

void setup() {
  Serial.begin(9600);
  
  // Initialize LED pins for each qubit
  for(byte i = 0; i < NUM_QUBITS; i++) {
    pinMode(LED_PINS[i], OUTPUT);
    digitalWrite(LED_PINS[i], LOW);
  }
  
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  
  Serial.println(F("\n=== Quantum Simulator (UNIVERSAL) ==="));
  Serial.print(F("Qubits: "));
  Serial.print(NUM_QUBITS);
  Serial.print(F(" | States: "));
  Serial.println(NUM_STATES);
  
  Serial.println(F("\nGates:"));
  Serial.println(F("  H q    - Hadamard"));
  Serial.println(F("  X q    - Pauli-X"));
  Serial.println(F("  Y q    - Pauli-Y"));
  Serial.println(F("  Z q    - Pauli-Z"));
  Serial.println(F("  S q    - S gate"));
  Serial.println(F("  T q    - T gate"));
  Serial.println(F("  RY θ q - RY(θ) on qubit q"));
  Serial.println(F("  CNOT c t"));
  Serial.println(F("  CZ c t"));
  Serial.println(F("  SWAP c t"));
  Serial.println(F("  CCZ c0 c1 t - Toffoli (3-qubit)"));
  Serial.println(F("\nCommands:"));
  Serial.println(F("  BELL c t     - Bell state on qubits c,t"));
  Serial.println(F("  RESET        - |00...0>"));
  Serial.println(F("  MEASURE n    - n measurement shots"));
  Serial.println(F("  STATE        - Print amplitudes"));
  Serial.println(F("  HELP         - This menu"));
  
  resetState();
}

// ===== STATE INITIALIZATION =====
void resetState() {
  for(int i = 0; i < NUM_STATES; i++) {
    state_r[i] = (i == 0) ? 1.0 : 0.0;
    state_i[i] = 0.0;
  }
}

// ===== BITWISE SCALING ALGORITHM: SINGLE-QUBIT GATES =====
// Apply a 2x2 unitary matrix to a target qubit using bitwise index pairing
void applyGeneralSingleGate(byte target, float matrix_r[2][2], float matrix_i[2][2]) {
  if(target >= NUM_QUBITS) {
    Serial.println(F("Error: qubit out of range"));
    return;
  }
  
  int target_mask = 1 << target;  // Bitmask isolating the target qubit bit
  
  // Loop through half the state space; pair up indices dynamically
  for(int i = 0; i < NUM_STATES; i++) {
    if((i & target_mask) == 0) {  // Only process states where target qubit is |0>
      int i0 = i;                  // Index where target qubit is |0>
      int i1 = i | target_mask;    // Index where target qubit is |1>
      
      // Cache current values to avoid overwriting mid-calculation
      float r0 = state_r[i0], i0_val = state_i[i0];
      float r1 = state_r[i1], i1_val = state_i[i1];
      
      // Complex matrix multiplication: state' = M * state
      // New |0> = M[0][0]*|0> + M[0][1]*|1>
      state_r[i0] = matrix_r[0][0]*r0 - matrix_i[0][0]*i0_val + 
                    matrix_r[0][1]*r1 - matrix_i[0][1]*i1_val;
      state_i[i0] = matrix_r[0][0]*i0_val + matrix_i[0][0]*r0 + 
                    matrix_r[0][1]*i1_val + matrix_i[0][1]*r1;
      
      // New |1> = M[1][0]*|0> + M[1][1]*|1>
      state_r[i1] = matrix_r[1][0]*r0 - matrix_i[1][0]*i0_val + 
                    matrix_r[1][1]*r1 - matrix_i[1][1]*i1_val;
      state_i[i1] = matrix_r[1][0]*i0_val + matrix_i[1][0]*r0 + 
                    matrix_r[1][1]*i1_val + matrix_i[1][1]*r1;
    }
  }
}

// ===== STANDARD SINGLE-QUBIT GATES =====
void applyH(byte qubit) {
  float h = pgm_read_float(&INVSQRT2);
  float m_r[2][2] = {{h, h}, {h, -h}};
  float m_i[2][2] = {{0, 0}, {0, 0}};
  applyGeneralSingleGate(qubit, m_r, m_i);
}

void applyX(byte qubit) {
  float m_r[2][2] = {{0, 1}, {1, 0}};
  float m_i[2][2] = {{0, 0}, {0, 0}};
  applyGeneralSingleGate(qubit, m_r, m_i);
}

void applyY(byte qubit) {
  float m_r[2][2] = {{0, 0}, {0, 0}};
  float m_i[2][2] = {{0, -1}, {1, 0}};
  applyGeneralSingleGate(qubit, m_r, m_i);
}

void applyZ(byte qubit) {
  float m_r[2][2] = {{1, 0}, {0, -1}};
  float m_i[2][2] = {{0, 0}, {0, 0}};
  applyGeneralSingleGate(qubit, m_r, m_i);
}

void applyS(byte qubit) {
  float m_r[2][2] = {{1, 0}, {0, 0}};
  float m_i[2][2] = {{0, 0}, {0, 1}};
  applyGeneralSingleGate(qubit, m_r, m_i);
}

void applyT(byte qubit) {
  float c = pgm_read_float(&COS_PI_8);
  float s = pgm_read_float(&SIN_PI_8);
  float m_r[2][2] = {{1, 0}, {0, c}};
  float m_i[2][2] = {{0, 0}, {0, s}};
  applyGeneralSingleGate(qubit, m_r, m_i);
}

void applyRY(byte qubit, float angle) {
  float c = cos(angle / 2.0);
  float s = sin(angle / 2.0);
  float m_r[2][2] = {{c, -s}, {s, c}};
  float m_i[2][2] = {{0, 0}, {0, 0}};
  applyGeneralSingleGate(qubit, m_r, m_i);
}
// ===== TWO-QUBIT GATES =====
// CNOT: control flips target if control is |1>
void applyCNOT(byte control, byte target) {
  if(control >= NUM_QUBITS || target >= NUM_QUBITS || control == target) {
    Serial.println(F("Error: invalid CNOT qubits"));
    return;
  }
  
  int ctrl_mask = 1 << control;
  int tgt_mask = 1 << target;
  
  for(int i = 0; i < NUM_STATES; i++) {
    // Only flip target if control qubit is |1>
    if((i & ctrl_mask) != 0) {
      // Flip the target bit: |...c...t...> -> |...c...(NOT t)...>
      int j = i ^ tgt_mask;  // XOR flips the target bit
      
      // Swap amplitudes: this implements the X on target
      if(i < j) {  // Avoid double-swap
        float temp_r = state_r[i], temp_i = state_i[i];
        state_r[i] = state_r[j]; state_i[i] = state_i[j];
        state_r[j] = temp_r; state_i[j] = temp_i;
      }
    }
  }
}

// Controlled-Z: applies phase if both qubits are |1>
void applyCZ(byte control, byte target) {
  if(control >= NUM_QUBITS || target >= NUM_QUBITS || control == target) {
    Serial.println(F("Error: invalid CZ qubits"));
    return;
  }
  
  int both_mask = (1 << control) | (1 << target);
  
  for(int i = 0; i < NUM_STATES; i++) {
    if((i & both_mask) == both_mask) {
      state_r[i] = -state_r[i];
      state_i[i] = -state_i[i];
    }
  }
}

// SWAP: exchange two qubits
void applySWAP(byte q0, byte q1) {
  if(q0 >= NUM_QUBITS || q1 >= NUM_QUBITS || q0 == q1) {
    Serial.println(F("Error: invalid SWAP qubits"));
    return;
  }
  
  int m0 = 1 << q0;
  int m1 = 1 << q1;
  
  for(int i = 0; i < NUM_STATES; i++) {
    int b0 = (i & m0) >> q0;
    int b1 = (i & m1) >> q1;
    
    if(b0 != b1) {
      int j = i ^ m0 ^ m1;  // Flip both target bits
      
      if(i < j) {  // Avoid double-swapping
        float temp_r = state_r[i], temp_i = state_i[i];
        state_r[i] = state_r[j]; state_i[i] = state_i[j];
        state_r[j] = temp_r; state_i[j] = temp_i;
      }
    }
  }
}

// ===== THREE-QUBIT GATE: CCZ (TOFFOLI) =====
// CCZ(c0, c1, target): applies Z gate to target if both c0 and c1 are |1>
// Decomposition: T†(t), CNOT(c1, t), T(t), CNOT(c0, t), T†(t), CNOT(c1, t), T(t), CNOT(c0, t)
// Plus T† on c0, T on c1, CNOT(c0, c1), and Hadamard-based phases
// Standard efficient decomposition uses ~8 gates
// ===== THREE-QUBIT GATE: CCZ (TOFFOLI) =====
void applyCCZ(byte c0, byte c1, byte target) {
  if(c0 >= NUM_QUBITS || c1 >= NUM_QUBITS || target >= NUM_QUBITS) {
    Serial.println(F("Error: qubit out of range"));
    return;
  }
  
  if(c0 == c1 || c0 == target || c1 == target) {
    Serial.println(F("Error: CCZ qubits must be distinct"));
    return;
  }
  
  // Pre-compute T and T† matrices
  float c = pgm_read_float(&COS_PI_8);
  float s = pgm_read_float(&SIN_PI_8);
  
  float t_r[2][2] = {{1, 0}, {0, c}};
  float t_i[2][2] = {{0, 0}, {0, s}};
  
  float tdag_r[2][2] = {{1, 0}, {0, c}};
  float tdag_i[2][2] = {{0, 0}, {0, -s}};
  
  Serial.print(F("CCZ("));
  Serial.print(c0); Serial.print(F(", "));
  Serial.print(c1); Serial.print(F(", "));
  Serial.print(target); Serial.println(F(")"));
  
  // Standard decomposition (Nielsen & Chuang):
  // CCZ = CNOT(c0,c1) · T†(c1) · CNOT(c0,c1) · T(c1) · 
  //       CNOT(c1,t) · T†(t) · CNOT(c0,t) · T(t) · 
  //       CNOT(c1,t) · T†(t) · CNOT(c0,t) · T(t) · 
  //       T†(c0) · CNOT(c0,c1)
  
  // Phase prep on control qubits
  applyGeneralSingleGate(c0, tdag_r, tdag_i);  // T†(c0)
  
  // Initial CNOT between controls
  applyCNOT(c0, c1);
  
  // Apply T†(c1)
  applyGeneralSingleGate(c1, tdag_r, tdag_i);
  
  // CNOT(c0, c1)
  applyCNOT(c0, c1);
  
  // Apply T(c1)
  applyGeneralSingleGate(c1, t_r, t_i);
  
  // Now the target-interaction block (4 CNOT-T pairs)
  // CNOT(c1, target)
  applyCNOT(c1, target);
  
  // T†(target)
  applyGeneralSingleGate(target, tdag_r, tdag_i);
  
  // CNOT(c0, target)
  applyCNOT(c0, target);
  
  // T(target)
  applyGeneralSingleGate(target, t_r, t_i);
  
  // CNOT(c1, target)
  applyCNOT(c1, target);
  
  // T†(target)
  applyGeneralSingleGate(target, tdag_r, tdag_i);
  
  // CNOT(c0, target)
  applyCNOT(c0, target);
  
  // T(target)
  applyGeneralSingleGate(target, t_r, t_i);
  
  // Final control-qubit phase correction
  applyGeneralSingleGate(c1, tdag_r, tdag_i);  // T†(c1)
  
  // Final CNOT between controls
  applyCNOT(c0, c1);
}

// ===== SPECIAL CIRCUIT PATTERNS =====
void createBellState(byte q0, byte q1) {
  if(q0 >= NUM_QUBITS || q1 >= NUM_QUBITS || q0 == q1) {
    Serial.println(F("Error: invalid qubits for Bell state"));
    return;
  }
  
  resetState();
  applyH(q0);
  applyCNOT(q0, q1);
  
  Serial.print(F("Bell state on qubits "));
  Serial.print(q0);
  Serial.print(F(", "));
  Serial.println(q1);
}

// ===== MEASUREMENT =====
byte measureState() {
  float prob[NUM_STATES], sum = 0;
  
  for(int i = 0; i < NUM_STATES; i++) {
    prob[i] = state_r[i]*state_r[i] + state_i[i]*state_i[i];
    sum += prob[i];
  }
  
  float r = random(10000) / 10000.0;
  float cumulative = 0;
  
  for(int i = 0; i < NUM_STATES; i++) {
    cumulative += prob[i] / sum;
    if(r <= cumulative) return i;
  }
  return NUM_STATES - 1;
}

void displayResult(byte result) {
  // Extract each qubit bit and drive corresponding LED
  // Bit 0 (rightmost) = qubit 0, bit 1 = qubit 1, etc.
  for(byte i = 0; i < NUM_QUBITS; i++) {
    byte bit_value = (result >> i) & 1;  // Extract bit i
    digitalWrite(LED_PINS[i], bit_value ? HIGH : LOW);
  }
}

void singleShot() {
  byte result = measureState();
  displayResult(result);
  
  Serial.print(F("|"));
  for(byte i = NUM_QUBITS - 1; i < NUM_QUBITS; i--) {
    Serial.print((result >> i) & 1);
  }
  Serial.println(F(">"));
  
  delay(1000);
  
  // Turn off all LEDs
  for(byte i = 0; i < NUM_QUBITS; i++) {
    digitalWrite(LED_PINS[i], LOW);
  }
}

void runMeasurements(byte shots) {
  if(shots == 0) shots = 10;
  if(shots > 100) shots = 100;
  
  for(int i = 0; i < NUM_STATES; i++) measurements[i] = 0;
  
  for(byte i = 0; i < shots; i++) {
    byte result = measureState();
    measurements[result]++;
    displayResult(result);
    delay(100);
    
    // Turn off all LEDs
    for(byte j = 0; j < NUM_QUBITS; j++) {
      digitalWrite(LED_PINS[j], LOW);
    }
    delay(50);
  }
  
  Serial.println(F("Results:"));
  for(int i = 0; i < NUM_STATES; i++) {
    if(measurements[i] > 0) {
      Serial.print(F("|"));
      for(byte b = NUM_QUBITS - 1; b < NUM_QUBITS; b--) {
        Serial.print((i >> b) & 1);
      }
      Serial.print(F(">:"));
      Serial.print(measurements[i]);
      Serial.print(F("("));
      Serial.print((100 * measurements[i]) / shots);
      Serial.println(F("%)"));
    }
  }
}

void printState() {
  Serial.println(F("State:"));
  for(int i = 0; i < NUM_STATES; i++) {
    if(fabs(state_r[i]) > 0.001 || fabs(state_i[i]) > 0.001) {
      Serial.print(F("  |"));
      for(byte b = NUM_QUBITS - 1; b < NUM_QUBITS; b--) {
        Serial.print((i >> b) & 1);
      }
      Serial.print(F(">: "));
      Serial.print(state_r[i], 3);
      if(state_i[i] >= 0) Serial.print(F("+"));
      Serial.print(state_i[i], 3);
      Serial.println(F("i"));
    }
  }
}

// ===== SERIAL COMMAND PARSER (REWRITTEN) =====
void loop() {
  // Button check for single shot
  bool buttonState = digitalRead(BUTTON_PIN);
  if(buttonState == LOW && lastButtonState == HIGH) {
    delay(50);
    if(digitalRead(BUTTON_PIN) == LOW) {
      singleShot();
    }
  }
  lastButtonState = buttonState;
  
  if(Serial.available() > 0) {
    // Read the entire line
    String line = Serial.readStringUntil('\n');
    line.trim();
    
    // Skip empty lines
    if(line.length() == 0) return;
    
    // Split by spaces
    int firstSpace = line.indexOf(' ');
    String command, args;
    
    if(firstSpace > 0) {
      command = line.substring(0, firstSpace);
      args = line.substring(firstSpace + 1);
    } else {
      command = line;
      args = "";
    }
    
    command.trim();
    command.toUpperCase();
    args.trim();
    
    // Parse arguments manually
    int arg1 = -1, arg2 = -1, arg3 = -1;
    float farg1 = 0.0;
    
    if(args.length() > 0) {
      int space1 = args.indexOf(' ');
      if(space1 > 0) {
        String arg1_str = args.substring(0, space1);
        arg1_str.trim();
        if(arg1_str.length() > 0) {
          arg1 = atoi(arg1_str.c_str());
          farg1 = atof(arg1_str.c_str());
        }
        
        args = args.substring(space1 + 1);
        args.trim();
        
        int space2 = args.indexOf(' ');
        if(space2 > 0) {
          String arg2_str = args.substring(0, space2);
          arg2_str.trim();
          if(arg2_str.length() > 0) arg2 = atoi(arg2_str.c_str());
          
          args = args.substring(space2 + 1);
          args.trim();
          
          if(args.length() > 0) arg3 = atoi(args.c_str());
        } else {
          if(args.length() > 0) arg2 = atoi(args.c_str());
        }
      } else {
        String arg1_str = args;
        arg1_str.trim();
        if(arg1_str.length() > 0) {
          arg1 = atoi(arg1_str.c_str());
          farg1 = atof(arg1_str.c_str());
        }
      }
    }
    
    // Execute command
    if(command == "H" || command == "X" || command == "Y" || command == "Z" || 
       command == "S" || command == "T") {
      if(arg1 >= 0 && arg1 < NUM_QUBITS) {
        Serial.print(command);
        Serial.print(F(" on qubit "));
        Serial.println(arg1);
        
        if(command == "H") applyH(arg1);
        else if(command == "X") applyX(arg1);
        else if(command == "Y") applyY(arg1);
        else if(command == "Z") applyZ(arg1);
        else if(command == "S") applyS(arg1);
        else if(command == "T") applyT(arg1);
        
        printState();
      } else {
        Serial.println(F("Error: qubit out of range"));
      }
    }
    else if(command == "RY") {
      // Format: RY angle qubit (e.g., "RY 1.5707963 5")
      if(arg1 >= 0 && arg2 >= 0 && arg2 < NUM_QUBITS) {
        float angle = farg1;
        byte qubit = arg2;
        Serial.print(F("RY("));
        Serial.print(angle);
        Serial.print(F(") on qubit "));
        Serial.println(qubit);
        applyRY(qubit, angle);
        printState();
      } else {
        Serial.print(F("Error: RY format is 'RY angle qubit', got arg1="));
        Serial.print(arg1);
        Serial.print(F(" arg2="));
        Serial.println(arg2);
      }
    }
    else if(command == "CNOT") {
      if(arg1 >= 0 && arg2 >= 0 && arg1 < NUM_QUBITS && arg2 < NUM_QUBITS && arg1 != arg2) {
        Serial.print(F("CNOT: control="));
        Serial.print(arg1);
        Serial.print(F(" target="));
        Serial.println(arg2);
        applyCNOT(arg1, arg2);
        printState();
      } else {
        Serial.println(F("Error: invalid CNOT qubits"));
      }
    }
    else if(command == "CZ") {
      if(arg1 >= 0 && arg2 >= 0 && arg1 < NUM_QUBITS && arg2 < NUM_QUBITS && arg1 != arg2) {
        Serial.print(F("CZ on qubits "));
        Serial.print(arg1);
        Serial.print(F(", "));
        Serial.println(arg2);
        applyCZ(arg1, arg2);
        printState();
      } else {
        Serial.println(F("Error: invalid CZ qubits"));
      }
    }
    else if(command == "SWAP") {
      if(arg1 >= 0 && arg2 >= 0 && arg1 < NUM_QUBITS && arg2 < NUM_QUBITS && arg1 != arg2) {
        Serial.print(F("SWAP qubits "));
        Serial.print(arg1);
        Serial.print(F(", "));
        Serial.println(arg2);
        applySWAP(arg1, arg2);
        printState();
      } else {
        Serial.println(F("Error: invalid SWAP qubits"));
      }
    }
    else if(command == "CCZ") {
      if(arg1 >= 0 && arg2 >= 0 && arg3 >= 0 && 
         arg1 < NUM_QUBITS && arg2 < NUM_QUBITS && arg3 < NUM_QUBITS && 
         arg1 != arg2 && arg1 != arg3 && arg2 != arg3) {
        Serial.print(F("CCZ("));
        Serial.print(arg1);
        Serial.print(F(", "));
        Serial.print(arg2);
        Serial.print(F(", "));
        Serial.print(arg3);
        Serial.println(F(")"));
        applyCCZ(arg1, arg2, arg3);
        printState();
      } else {
        Serial.println(F("Error: invalid CCZ qubits"));
      }
    }
    else if(command == "BELL") {
      if(arg1 >= 0 && arg2 >= 0 && arg1 < NUM_QUBITS && arg2 < NUM_QUBITS && arg1 != arg2) {
        createBellState(arg1, arg2);
        printState();
      } else {
        Serial.println(F("Error: invalid qubits"));
      }
    }
    else if(command == "RESET") {
      Serial.println(F("Reset to |00...0>"));
      resetState();
      printState();
    }
    else if(command == "MEASURE") {
      byte shots = (arg1 > 0) ? arg1 : 10;
      runMeasurements(shots);
    }
    else if(command == "STATE") {
      printState();
    }
    else if(command == "HELP") {
      Serial.println(F("Commands (see startup for syntax)"));
    }
    else if(command.length() > 0) {
      Serial.print(F("Unknown command: "));
      Serial.println(command);
    }
  }
}
