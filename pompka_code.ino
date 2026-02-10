#include <Wire.h>
#include <LiquidCrystal_PCF8574.h>
#include <Servo.h>
#include <EEPROM.h>
#include <FastAccelStepper.h>

#define LCD_ADDR  0x27

#define BTN_BACK  2
#define BTN_NEXT  9
#define BTN_PREV  3
#define BTN_OK    10
#define BTN_5     5
#define END_R     12
#define END_L     13

#define DIR_M1 4
#define STEP_M1 6
#define DIR_M2 7
#define STEP_M2 8

enum PumpMode { IDLE_MODE, PUMP_MODE, FILL_MODE };

//const int servoPin1 = A1; //odpow no
const int servoPin2 = A2; //m2 out nc
const int servoPin3 = A3; //m2 in no
const int servoPin4 = A0; //m1 in nc
const int servoPin5 = 11; //m1 out nc

Servo servo2, servo3, servo4, servo5;
Servo servo1;

typedef struct {
  String label;
  int minVal;
  int maxVal;
  int currentVal;
  void (*handler)();
} STRUCT_MENUPOS;

typedef enum {
  BACK, NEXT, PREV, OK, NONE
} ENUM_BUTTON;

LiquidCrystal_PCF8574 lcd(LCD_ADDR);
STRUCT_MENUPOS menu[5];

int currentMenuPos = 0;
int menuSize;
bool isInLowerLevel = false;
int tempVal;
bool isBusy = false;
long motor1Pos = 0;
long motor2Pos = 0;
bool isStopped = false;

float syringeDiameter = 20.0; // mm
float syringeLength   = 60.0; // mm
float pumpSpeed = 5.0;           // mm/min – ustawiane w UI
const float leadMM = 2.0;        // mm na obrót śruby
const int stepsPerRev = 512000;    // kroki/obr (1/32 mikrokrok)
const float stepsPerMM = (float)stepsPerRev / leadMM;

inline void openS2()  { servo2.write(180); 
  } // M2 OUT (nc)
inline void closeS2() { servo2.write(0); 
  }
inline void openS3()  { servo3.write(0);   
} // M2 IN  (no)
inline void closeS3() { servo3.write(180); 
}

inline void openS4()  { servo4.write(0);   
} // M1 IN  (nc)
inline void closeS4() { servo4.write(180); 
}

inline void openS5()  { servo5.write(180);
 } // M1 OUT (nc)
inline void closeS5() { servo5.write(0);
   }

const int EEPROM_ADDR = 0;
const int addrPumpSpeed = 20; 

FastAccelStepperEngine engine;
FastAccelStepper *stepper1;
FastAccelStepper *stepper2;

void func1();
void func2();
void func3();
void func4();
void testHandle();

void setup() {
  Serial.begin(9600);
  lcd.begin(16, 2);
  lcd.setBacklight(255);

  stepper1 = engine.stepperConnectToPin(STEP_M1);
  if (stepper1) {
    stepper1->setDirectionPin(DIR_M1);
    stepper1->setAcceleration(20000);     // przyspieszenie
  }

  stepper2 = engine.stepperConnectToPin(STEP_M2);
  if (stepper2) {
    stepper2->setDirectionPin(DIR_M2);
    stepper2->setAcceleration(20000);     // przyspieszenie
  }

  pinMode(BTN_NEXT, INPUT_PULLUP);
  pinMode(BTN_PREV, INPUT_PULLUP);
  pinMode(BTN_BACK, INPUT_PULLUP);
  pinMode(BTN_OK, INPUT_PULLUP);
  pinMode(BTN_5, INPUT_PULLUP);
  pinMode(END_R, INPUT_PULLUP);
  pinMode(END_L, INPUT_PULLUP);

  //pinMode(DIR_M1, OUTPUT);
  //pinMode(STEP_M1, OUTPUT);
  //pinMode(DIR_M2, OUTPUT);
  //pinMode(STEP_M2, OUTPUT);

  //servo1.attach(servoPin1);
  servo2.attach(servoPin2);
  servo3.attach(servoPin3);
  servo4.attach(servoPin4);
  servo5.attach(servoPin5);

  menu[0] = {"Kalibracja", 0, 0, 0, funcKalibracja};
  menu[1] = {"Ust. strzykaw." ,0, 0, 0, funcUstawStryzawke};
  menu[2] = {"Odpowietrzanie", 0, 0, 0, funcOdpowietrzanie};
  menu[3] = {"Praca", 0, 0, 0, funcPraca};
  menu[4] = {"Test", 0, 4, 0, testHandle};

  menuSize = sizeof(menu)/sizeof(STRUCT_MENUPOS);
  EEPROM.get(addrPumpSpeed, pumpSpeed);
  if (isnan(pumpSpeed) || pumpSpeed < 0 || pumpSpeed > 200.0) {
    pumpSpeed = 5.0;
  }
}

void loop() {
  if (!isBusy) {
    drawMenu();
  }
}

ENUM_BUTTON getButton() {
  if(!digitalRead(BTN_BACK)) return BACK;
  if(!digitalRead(BTN_NEXT)) return NEXT;
  if(!digitalRead(BTN_PREV)) return PREV;
  if(!digitalRead(BTN_OK)) return OK;

  return NONE;
}

void drawMenu() {
  static unsigned long lastRead = 0;
  static ENUM_BUTTON lastPressedButton = OK;
  static unsigned int isPressedSince = 0;
  int autoSwitchTime = 500;

  ENUM_BUTTON pressedButton = getButton();

  if(pressedButton == NONE && lastRead != 0) {
    isPressedSince = 0;
    return;
  }
  if(pressedButton != lastPressedButton) {
    isPressedSince = 0;
  }

  if(isPressedSince > 3) autoSwitchTime = 70;
  if(lastRead != 0 && millis() - lastRead < autoSwitchTime && pressedButton == lastPressedButton) return;

  isPressedSince++;
  lastRead = millis();
  lastPressedButton = pressedButton;
  
  switch(pressedButton) {
    case NEXT: handleNext(); break;
    case PREV: handlePrev(); break;
    case BACK: handleBack(); break;
    case OK: handleOk(); break;
  }

  lcd.home();
  lcd.clear();
  if(isInLowerLevel) {
    lcd.print(menu[currentMenuPos].label);
    lcd.setCursor(0, 1);
    lcd.print(F("> "));

    if(menu[currentMenuPos].handler != NULL) {
      (*(menu[currentMenuPos].handler))();
    } else {
      lcd.print(tempVal);
    }
  } else {
    lcd.print(F("Menu glowne"));
    lcd.setCursor(0, 1);
    lcd.print(F("> "));

    lcd.print(menu[currentMenuPos].label);
  }
}

void handleNext() {
  if(isInLowerLevel) {
    tempVal++;
    if(tempVal > menu[currentMenuPos].maxVal) tempVal = menu[currentMenuPos].maxVal;
  } else {
    currentMenuPos = (currentMenuPos + 1) % menuSize;
  }
}

void handlePrev() {
  if(isInLowerLevel) {
    tempVal--;
    if(tempVal < menu[currentMenuPos].minVal) tempVal = menu[currentMenuPos].minVal;
  } else {
    currentMenuPos--;
    if(currentMenuPos < 0) currentMenuPos = menuSize - 1;
  }
}

void handleBack() {
  if(isInLowerLevel) {
    isInLowerLevel = false;
  }
}

void handleOk() {
  if(menu[currentMenuPos].handler != NULL && menu[currentMenuPos].maxVal <= menu[currentMenuPos].minVal) {
    (*(menu[currentMenuPos].handler))();
    return;
  }

   //testHandle
  if (isInLowerLevel && menu[currentMenuPos].handler == testHandle) {
    switch(tempVal) {
      case 0: func1(); break;
      case 1: func2(); break;
      case 2: func3(); break;
      case 3: func4(); break;
      case 4: func5(); break;
    }
    isInLowerLevel = false;
    return;
  }
  if(isInLowerLevel) {
    menu[currentMenuPos].currentVal = tempVal;
    isInLowerLevel = false;
  } else {
    tempVal = menu[currentMenuPos].currentVal;
    isInLowerLevel = true;
  }
}


void defaultPrint() {
  lcd.print("bababooey");
}

void testHandle() {
  String options[] = {"Wyswietlacz", "Motory", "Serwa", "Przyciski","Ust. manualne"};
  lcd.print(options[tempVal]);
}

void func1() {
  isBusy=true;
  Serial.println("Test wyswietlacza");

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("0123456789!@#$%&");  // 16 znaków w 1. linijce
  lcd.setCursor(0, 1);
  lcd.print("ABCDEFGHIJKLMNOPR");  // 16 znaków w 2. linijce

  while (digitalRead(BTN_BACK)) {
    delay(10);
  }

  while (!digitalRead(BTN_BACK)) {
    delay(10);
    lcd.clear();
    isBusy = false;
  }
}


void func2() {
  isBusy = true;

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("M1F  M2F  M2B");
  lcd.setCursor(0, 1);
  lcd.print("M1B  ESC");

  while (true) {
    //if (digitalRead(BTN_NEXT) == LOW) {
      //digitalWrite(DIR_M1, HIGH);
      //stepMotor(STEP_M1);
    //}

    //if (digitalRead(BTN_PREV) == LOW) {
    //  digitalWrite(DIR_M1, LOW);
     // stepMotor(STEP_M1);
  //  }

   // if (digitalRead(BTN_OK) == LOW) {
   //   digitalWrite(DIR_M2, HIGH);
   //   stepMotor(STEP_M2);
   // }

   // if (digitalRead(BTN_5) == LOW) {
    //  digitalWrite(DIR_M2, LOW);
   //   stepMotor(STEP_M2);
   // }

    if (digitalRead(BTN_BACK) == LOW) {
      break;
    }
  }
  lcd.clear();
  isBusy = false;
}


void func3() {
  isBusy = true;

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("N/C RUN N/C");
  lcd.setCursor(0, 1);
  lcd.print("N/C ESC");

  bool lastButtonState = HIGH;
  bool rotated = false;

  while (true) {
    bool currentButtonState = digitalRead(BTN_OK);

    if (lastButtonState == HIGH && currentButtonState == LOW) {
      if (!rotated) {
        //servo1.write(180);
        servo2.write(180);
        servo3.write(180);
        servo4.write(180);
        servo5.write(180);
        rotated = true;
      } else {
        //servo1.write(0);
        servo2.write(0);
        servo3.write(0);
        servo4.write(0);
        servo5.write(0);
        rotated = false;
      }
    }

    lastButtonState = currentButtonState;

    if (digitalRead(BTN_BACK) == LOW) {
      while (digitalRead(BTN_BACK) == LOW) delay(10); // debounce
      break;
    }
  }
  lcd.clear();
  isBusy = false;
}

const int testButtonPins[] = {2, 3, 5, 9, 10, 12, 13};
const int testButtonCount = sizeof(testButtonPins) / sizeof(testButtonPins[0]);

const char* buttonMessages[] = {
  "Litwo Ojczyzno Moja",
  "Ty jestes jak zdrowie",
  "Ile cie cenic ten",
  "Tylko sie dowie",
  "Kto cie stracil",
  "Dzis pieknosc twa"
};

void stepMotor(int stepPin) {
    digitalWrite(stepPin, HIGH);
    delayMicroseconds(500); // Adjust speed
    digitalWrite(stepPin, LOW);
    delayMicroseconds(500);
}

void func4() {
  isBusy = true;

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Test przyciskow");

  while (true) {
    if (digitalRead(BTN_BACK) == LOW) {
            break;  // Exit test
    }

    for (int i = 0; i < testButtonCount; i++) {
      if (digitalRead(testButtonPins[i]) == LOW) {
        lcd.clear();
        lcd.setCursor(0, 0);
        lcd.print(buttonMessages[i]);
        lcd.setCursor(0, 1);
        lcd.print("Pin: ");
        lcd.print(testButtonPins[i]);
      }
    }
    delay(10);  // Small loop delay
  }

  lcd.clear();
  isBusy = false;
}

void func5() {
  isBusy = true;
  long targetM1 = motor1Pos;
  long targetM2 = motor2Pos;
  bool editM1 = true;  // true = editing M1, false = M2

  unsigned long lastBlink = 0;
  bool blinkOn = true;

  lcd.clear();

  while (true) {
    // Obsługa wyboru silnika
    if (digitalRead(BTN_5) == LOW) {
      editM1 = !editM1;
      delay(300); // Debounce
    }

    // Zmiana wartości
    if (digitalRead(BTN_NEXT) == LOW) {
      if (editM1) targetM1 += 10; else targetM2 += 10;
      delay(100);  // Adjust repeat speed
    }

    if (digitalRead(BTN_PREV) == LOW) {
      if (editM1 && targetM1 >= 10) targetM1 -= 10;
      if (!editM1 && targetM2 >= 10) targetM2 -= 10;
      delay(100);
    }

    // Wyjście
    if (digitalRead(BTN_BACK) == LOW) {
      break;
    }

    // Miganie aktywnej pozycji
    if (millis() - lastBlink > 500) {
      blinkOn = !blinkOn;
      lastBlink = millis();
    }

    // Wyświetl
    lcd.setCursor(0, 0);
    lcd.print("M1     M2");

    lcd.setCursor(0, 1);
    if (editM1 && !blinkOn) {
      lcd.print("     ");
    } else {
      lcd.print(targetM1);
    }

    lcd.setCursor(6, 1);
    if (!editM1 && !blinkOn) {
      lcd.print("     ");
    } else {
      lcd.print(targetM2);
    }

    //if (motor1Pos != targetM1) moveToPosition(1, targetM1);
    //if (motor2Pos != targetM2) moveToPosition(2, targetM2);

    delay(10);
  }

  isBusy = false;
}

void funcKalibracja() {
  isBusy = true;
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Kalibracja...");


  //servo1.write(0);    // S1 otwarte
  servo2.write(180);  // S2 otwarte 
  servo3.write(0);    // S3 otwarte
  servo4.write(0);    // S4 otwarte
  servo5.write(180);  // S5 otwarte
  delay(500);

  // --- Kalibracja M1 ---
  lcd.setCursor(0, 1);
  lcd.print("M1 -> 0");
  stepper1->setSpeedInHz(10000);
  stepper1->move(10000000);
  if (digitalRead(END_R) == LOW){ stepper1->forceStop();}


  // --- Kalibracja M2 ---
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Kalibracja...");
  lcd.setCursor(0, 1);
  lcd.print("M2 -> 0");
  stepper2->setSpeedInHz(10000);
  stepper2->move(10000000);
  if (digitalRead(END_L) == LOW){ stepper2->forceStop();}


  //servo1.write(180);  // S1 zamknięte
  servo2.write(0);    // S2 zamknięte
  servo3.write(180);  // S3 zamknięte
  servo4.write(180);  // S4 zamknięte
  servo5.write(0);    // S5 zamknięte

  // --- Zerowanie pozycji silników ---
  motor1Pos = 0;
  motor2Pos = 0;

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Kalibracja OK");
  delay(1000);
  isBusy = false;
}

//void moveToPosition(int motor, long targetPos) {
  //long* currentPos;
  //int dirPin, stepPin;
//
  //if (motor == 1) {
    //currentPos = &motor1Pos;
    //dirPin = DIR_M1;
    //stepPin = STEP_M1;
 // } else {
   // currentPos = &motor2Pos;
    //dirPin = DIR_M2;
   //stepPin = STEP_M2;
 // }

  //while (*currentPos != targetPos) {
   // if (*currentPos < targetPos) {
      //digitalWrite(dirPin, LOW);  // ← teraz LOW = ruch "do przodu"
      //stepMotor(stepPin);
     // (*currentPos)++;
    //} else if (*currentPos > targetPos) {
     // digitalWrite(dirPin, HIGH);  // ← teraz HIGH = ruch "do tyłu"
     // stepMotor(stepPin);
   //   (*currentPos)--;
 //   }
//  }
//}

void saveSyringeSettings() {
  EEPROM.put(EEPROM_ADDR, syringeDiameter);
  EEPROM.put(EEPROM_ADDR + sizeof(float), syringeLength);
}

void loadSyringeSettings() {
  EEPROM.get(EEPROM_ADDR, syringeDiameter);
  EEPROM.get(EEPROM_ADDR + sizeof(float), syringeLength);
  
  // zabezpieczenie przed śmieciami
  if (syringeDiameter <= 0 || syringeDiameter > 1000 || isnan(syringeDiameter)) syringeDiameter = 20.0;
  if (syringeLength <= 0 || syringeLength > 1000 || isnan(syringeLength)) syringeLength = 60.0;
}

void funcUstawStryzawke() {
  bool editingDiameter = true;  
  unsigned long lastBlink = 0;
  bool blinkState = true;
  isBusy = true;

  loadSyringeSettings();

  lcd.clear();

  while (true) {
    // --- Wyświetlanie ---
    lcd.setCursor(0, 0);
    lcd.print("Sr. mm        Dl. mm");

    // Średnica
    lcd.setCursor(0, 1);
    if (editingDiameter && !blinkState) {
      lcd.print("    "); // miganie
    } else {
      lcd.print(syringeDiameter, 1);
    }

    // Długość
    lcd.setCursor(12, 1);
    if (!editingDiameter && !blinkState) {
      lcd.print("    "); // miganie
    } else {
      lcd.print(syringeLength, 1);
    }

    // Miganie co 500 ms
    if (millis() - lastBlink >= 500) {
      blinkState = !blinkState;
      lastBlink = millis();
    }


    if (digitalRead(BTN_NEXT) == LOW) {
      if (editingDiameter) syringeDiameter += 0.1;
      else syringeLength += 0.1;
    }

    if (digitalRead(BTN_PREV) == LOW) {
      if (editingDiameter && syringeDiameter > 0.1) syringeDiameter -= 0.1;
      if (!editingDiameter && syringeLength > 0.1) syringeLength -= 0.1;
    }

    if (digitalRead(BTN_OK) == LOW) {
      editingDiameter = !editingDiameter;
    }

    if (digitalRead(BTN_BACK) == LOW) {
      saveSyringeSettings();
      break; // wyjście do menu
    }

    delay(50);
  }

  lcd.clear();
  lcd.print("Zapisano");
  delay(500);
  isBusy = false;
}

long calculateMaxSteps(float syringeLengthMM) {
  const float leadMM = 2;    // Lead screw pitch (mm per rev)
  const int stepsPerRev = 512000; // Motor full steps per rev (1.8°) [1/32]

  float revsNeeded = syringeLengthMM / leadMM;
  long totalSteps = revsNeeded * stepsPerRev;

  return totalSteps/2;
}

void funcOdpowietrzanie() {
  isBusy = true;
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Odpow....");
  isStopped = false;

  long maxSteps = calculateMaxSteps(syringeLength);

  while (true) {
    
    // === Step 1: Open servo 3 & 4, close others ===
    //servo1.write(180); // closed
    servo2.write(0);   // closed
    servo3.write(0);   // open
    servo4.write(0);   // open
    servo5.write(0);   // closed
    delay(300);

    // === Step 2: Move both motors to max range (slow) ===
    moveBothMotorsSimultaneous(maxSteps, 1000);

    // === Step 3: Close servo 3 & 4, open servo 1 ===
    servo3.write(180); // closed
    servo4.write(180); // closed
    //servo1.write(0);   // open
    servo2.write(180); // open
    servo5.write(180); // open
    delay(300);

    // === Step 4: Move both motors to home ===
    moveBothMotorsHomeSimultaneous();
    delay(300);
    if (isStopped==true) break;
  }

  lcd.clear(); 
  delay(500);
  isBusy = false;
}

void moveBothMotorsSimultaneous(long targetPos, int stepDelayMicros) {
  int dir1 = (motor1Pos < targetPos) ? -1 : 1;
  int dir2 = (motor2Pos < targetPos) ? -1 : 1;

  //digitalWrite(DIR_M1, dir1);
  //digitalWrite(DIR_M2, dir2);

  while (motor1Pos != targetPos || motor2Pos != targetPos) {
    bool stepped = false;
    // --- Check for stop ---
    if (digitalRead(BTN_5) == LOW) {
      lcd.clear();
      lcd.print("Stopping...");
      isStopped = true;
      break;
    }
    stepper1->setSpeedInHz(20000);
    stepper1->move(targetPos);
    stepper2->setSpeedInHz(20000);
    stepper2->move(targetPos);
    // HIGH phase
    //if (motor1Pos != targetPos) {
      //digitalWrite(STEP_M1, HIGH);
      //stepped = true;
    //}
    //if (motor2Pos != targetPos) {
      //digitalWrite(STEP_M2, HIGH);
      //stepped = true;
    //}
    //if (stepped) delayMicroseconds(stepDelayMicros);

    // LOW phase
    //if (motor1Pos != targetPos) {
      //digitalWrite(STEP_M1, LOW);
     // motor1Pos += (dir1 == LOW) ? 1 : -1;
    //}
    //if (motor2Pos != targetPos) {
      //digitalWrite(STEP_M2, LOW);
     // motor2Pos += (dir2 == LOW) ? 1 : -1;
    //}
   // if (stepped) delayMicroseconds(stepDelayMicros);
  }
  stepper1->forceStop();
  stepper2->forceStop();
}

void moveBothMotorsHomeSimultaneous() {

    stepper1->setSpeedInHz(20000);
    stepper1->move(1000000);
    stepper2->setSpeedInHz(20000);
    stepper2->move(1000000);

  while (digitalRead(END_R) == HIGH || digitalRead(END_L) == HIGH) {
    //bool stepped = false;
    // --- Check for stop ---
    if (digitalRead(BTN_5) == LOW) {
      lcd.clear();
      lcd.print("Stopping...");
      isStopped = true;
      break;
    }

  //  // HIGH phase
  //  if (digitalRead(END_R) == HIGH) {
    //  digitalWrite(STEP_M1, HIGH);
      //stepped = true;
   //}
   // if (digitalRead(END_L) == HIGH) {
    //  digitalWrite(STEP_M2, HIGH);
     // stepped = true;
   // }
    //if (stepped) delayMicroseconds(1000);

    // LOW phase
   // if (digitalRead(END_R) == HIGH) {
     // digitalWrite(STEP_M1, LOW);
    //}
    //if (digitalRead(END_L) == HIGH) {
     // digitalWrite(STEP_M2, LOW);
   // }
   // if (stepped) delayMicroseconds(1000);
  }

  motor1Pos = 0;
  motor2Pos = 0;
  stepper1->forceStop();
  stepper2->forceStop();
}
void funcPraca() {
  isBusy = true;
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Tryb PRACA");

  long maxSteps = calculateMaxSteps(syringeLength);

  // --- 1. Startowe napełnienie obu strzykawek ---
  openS3(); // M2 IN
  openS4(); // M1 IN
  closeS2();
  closeS5();
  delay(300);
  moveBothMotorsSimultaneous(maxSteps, 800);
  closeS3();
  closeS4();

  // --- 2. Ustawienie prędkości w ml/min ---
  float syringeArea = PI * pow(syringeDiameter / 2.0, 2); 
  float mmPerMl = 1000.0 / syringeArea;                   
  float stepsPerMl = stepsPerMM * mmPerMl;                

  float flowRate = pumpSpeed; 
  unsigned long lastBlink = 0;
  bool blinkState = true;

  while (true) {
    lcd.setCursor(0, 0);
    lcd.print("Ustaw predkosc ");
    lcd.setCursor(0, 1);

    if (!blinkState) lcd.print("      ");
    else {
      lcd.print(flowRate, 1);
      lcd.print(" ml/min   ");
    }

    if (millis() - lastBlink > 500) {
      blinkState = !blinkState;
      lastBlink = millis();
    }

    if (digitalRead(BTN_NEXT) == LOW) { flowRate += 0.5; delay(200); }
    if (digitalRead(BTN_PREV) == LOW && flowRate > 0.5) { flowRate -= 0.5; delay(200); }
    if (digitalRead(BTN_OK) == LOW) {
      pumpSpeed = flowRate;
      EEPROM.put(addrPumpSpeed, pumpSpeed);
      break;
    }
    if (digitalRead(BTN_BACK) == LOW) {
      isBusy = false;
      return;
    }
  }

  // przelicz delay kroków
  float stepsPerMin = pumpSpeed * stepsPerMl;
  float stepDelayMicros = (60.0 * 1000000.0) / stepsPerMin;
  if (stepDelayMicros < 200) stepDelayMicros = 200;

  // --- 3. Główna pętla push-pull ---
  isStopped = false;
  while (!isStopped) {
    // --- 4. M1 pompuje, M2 napełnia ---
    openS5(); // M1 OUT
    closeS2(); closeS3(); closeS4();
    delay(200);

    moveTwoOpposite(1, 0, 2, maxSteps, (int)stepDelayMicros);

    // stop check
    if (digitalRead(BTN_5) == LOW) { stopWork(); break; }

    // --- 5. M2 pompuje, M1 napełnia ---
    closeS5();
    openS2(); // M2 OUT
    openS4(); // M1 IN
    delay(200);

    moveTwoOpposite(2, 0, 1, maxSteps, (int)stepDelayMicros);

    if (digitalRead(BTN_5) == LOW) { stopWork(); break; }

    // --- 6. wracamy do pkt. 3 (ustawiona prędkość już zapisana) ---
  }

  isBusy = false;
}

void stopWork() {
  lcd.clear();
  lcd.print("STOP");
  isStopped = true;
  closeS5();  closeS2();  closeS3();  closeS4();
}

void moveTwoOpposite(int motorA, long targetA, int motorB, long targetB, int stepDelayMicros) {
  long* posA = (motorA == 1) ? &motor1Pos : &motor2Pos;
  long* posB = (motorB == 1) ? &motor1Pos : &motor2Pos;
  int dirA = (targetA < *posA) ? HIGH : LOW;
  int dirB = (targetB < *posB) ? HIGH : LOW;
  int stepA = (motorA == 1) ? STEP_M1 : STEP_M2;
  int stepB = (motorB == 1) ? STEP_M1 : STEP_M2;
  int dirPinA = (motorA == 1) ? DIR_M1 : DIR_M2;
  int dirPinB = (motorB == 1) ? DIR_M1 : DIR_M2;

 // digitalWrite(dirPinA, dirA);
 // digitalWrite(dirPinB, dirB);

  while (*posA != targetA || *posB != targetB) {
      if (digitalRead(BTN_5) == LOW) {
      stopWork();       // ustawia isStopped = true
      return;           // natychmiast wyjście z funkcji
    }
  stepper1->move(targetA);
  stepper2->move(targetB);
   // bool stepped = false;
//
  //  if (*posA != targetA) {
    //  digitalWrite(stepA, HIGH);
      //stepped = true;
    //}
    //if (*posB != targetB) {
      //digitalWrite(stepB, HIGH);
      //stepped = true;
  //  }
 //   if (stepped) delayMicroseconds(stepDelayMicros);

   // if (*posA != targetA) {
     // digitalWrite(stepA, LOW);
      //*posA += (dirA == LOW) ? 1 : -1;
    //}
    //if (*posB != targetB) {
     // digitalWrite(stepB, LOW);
      //*posB += (dirB == LOW) ? 1 : -1;
    //}
    //if (stepped) delayMicroseconds(stepDelayMicros);
  }
}