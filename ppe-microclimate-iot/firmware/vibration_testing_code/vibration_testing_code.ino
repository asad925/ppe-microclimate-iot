// Vibration Module Full Test Suite (ESP32 Arduino Core v3.x)
// Default: GPIO 27 (ESP32-C3 SuperMini hole GPIO 4 ba 5 din)

const int VIB_PIN = 27;
const int PWM_FREQ_HZ = 25000;      // Audible whine komate 20-25 kHz
const int PWM_RESOLUTION_BITS = 8;  // 0..255

void setVibDuty(uint8_t duty) {
  ledcWrite(VIB_PIN, duty);
}

void vibOff() {
  setVibDuty(0);
}

void printMenu() {
  Serial.println("\n=== VIBRATION TEST MENU ===");
  Serial.println("1 : Basic ON/OFF Test");
  Serial.println("2 : Minimum Start Threshold Test");
  Serial.println("3 : PWM Ramp Up/Down Test");
  Serial.println("4 : Haptic Pattern Test (Double tap + Alert + SOS)");
  Serial.println("5 : Short Endurance / Heat Check (30s burst cycle)");
  Serial.println("a : Run ALL tests sequentially");
  Serial.println("s : STOP (0 duty)");
  Serial.println("d<0-255> : Direct duty, e.g. d180");
  Serial.println("============================");
}

void testBasicOnOff() {
  Serial.println("[TEST 1] Basic ON/OFF...");
  setVibDuty(255);
  delay(1000);
  vibOff();
  delay(800);
  Serial.println("[TEST 1] Done.");
}

void testMinStartDuty() {
  Serial.println("[TEST 2] Finding minimum startup duty (step 5)...");
  int firstSpinDuty = -1;

  for (int d = 40; d <= 255; d += 5) {
    setVibDuty(d);
    Serial.printf("  Duty: %d (%d%%) - Observe if motor starts\n", d, (d * 100) / 255);
    delay(450);
    // Watch/feel vibration; pause briefly if needed
  }

  vibOff();
  Serial.println("[TEST 2] Done. Note the lowest duty where vibration started.");
  delay(800);
}

void testPwmRamp() {
  Serial.println("[TEST 3] PWM Ramp Up & Down...");
  for (int d = 0; d <= 255; d += 15) {
    setVibDuty(d);
    delay(120);
  }
  for (int d = 255; d >= 0; d -= 15) {
    setVibDuty(d);
    delay(120);
  }
  vibOff();
  Serial.println("[TEST 3] Done.");
  delay(600);
}

void pulsePattern(uint8_t duty, int onMs, int offMs, int count) {
  for (int i = 0; i < count; i++) {
    setVibDuty(duty);
    delay(onMs);
    vibOff();
    delay(offMs);
  }
}

void testPatterns() {
  Serial.println("[TEST 4] Haptic Patterns...");
  Serial.println("  - Double tap");
  pulsePattern(200, 90, 90, 2);
  delay(500);

  Serial.println("  - Strong alert");
  pulsePattern(255, 450, 250, 2);
  delay(500);

  Serial.println("  - SOS burst");
  pulsePattern(220, 120, 120, 3);
  pulsePattern(255, 350, 150, 3);
  pulsePattern(220, 120, 120, 3);

  vibOff();
  Serial.println("[TEST 4] Done.");
  delay(600);
}

void testEnduranceBurst() {
  Serial.println("[TEST 5] Endurance / Thermal check (6 x [3s ON, 2s OFF])...");
  for (int cycle = 1; cycle <= 6; cycle++) {
    Serial.printf("  Cycle %d/6 ON\n", cycle);
    setVibDuty(230);
    delay(3000);
    vibOff();
    Serial.printf("  Cycle %d/6 OFF\n", cycle);
    delay(2000);
  }
  Serial.println("[TEST 5] Done. Check transistor & motor temperature.");
}

void runAllTests() {
  Serial.println("\n>>> RUNNING ALL VIBRATION TESTS <<<");
  testBasicOnOff();
  testMinStartDuty();
  testPwmRamp();
  testPatterns();
  testEnduranceBurst();
  vibOff();
  Serial.println(">>> ALL TESTS COMPLETE <<<\n");
}

void setup() {
  Serial.begin(115200);
  delay(300);

  if (!ledcAttach(VIB_PIN, PWM_FREQ_HZ, PWM_RESOLUTION_BITS)) {
    Serial.println("LEDC attach failed! Check VIB_PIN.");
    while (true) { delay(1000); }
  }

  vibOff();
  printMenu();
  runAllTests();
}

void loop() {
  if (Serial.available() > 0) {
    String cmd = Serial.readStringUntil('\n');
    cmd.trim();
    cmd.toLowerCase();

    if (cmd == "1") testBasicOnOff();
    else if (cmd == "2") testMinStartDuty();
    else if (cmd == "3") testPwmRamp();
    else if (cmd == "4") testPatterns();
    else if (cmd == "5") testEnduranceBurst();
    else if (cmd == "a") runAllTests();
    else if (cmd == "s") {
      vibOff();
      Serial.println("STOPPED (duty 0).");
    } else if (cmd.startsWith("d")) {
      int val = cmd.substring(1).toInt();
      val = constrain(val, 0, 255);
      setVibDuty((uint8_t)val);
      Serial.printf("Manual duty set to %d\n", val);
    } else if (cmd == "m" || cmd == "?") {
      printMenu();
    } else {
      Serial.println("Unknown command. Send 'm' for menu.");
    }
  }
}