/*
MINI KEYBOARD 9 PHIM + KY-040  -  Windows
  Board : Arduino Pro Micro (ATmega32U4)  ->  chon "Arduino Leonardo"
  Thu vien: HID-Project (cua NicoHood) - cai trong Library Manager
  Noi theo so do: 2 hang x 5 cot, diode 1N4148: VACH quay ve day COT (D5..D9)
  Ke ca phim 9: so do ve nguoc diode nay, hay han giong 8 cai con lai
*/
#include <HID-Project.h>

// ================= CHAN NOI =================
const byte ROW_PINS[2] = {A2, A1};          // A2: hang tren, A1: hang duoi
const byte COL_PINS[5] = {9, 8, 7, 6, 5};   // cot tu trai sang phai
const byte ENC_CLK = 2;   // neu chan 2, 3 khong nhan: doi sang 14, 15
const byte ENC_DT  = 3;
const byte ENC_SW  = 4;

// So phim tai [hang][cot], 0 = khong co phim
const byte KEY_NUM[2][5] = {
  {1, 2, 3, 4, 0},   // hang tren
  {5, 6, 7, 8, 9}    // hang duoi
};

// ================= CAI DAT ==================
const unsigned long DEBOUNCE_MS      = 10;
const unsigned long SHUTDOWN_HOLD_MS = 2000;  // giu phim 9 bao lau thi tat may
const bool HALF_STEP = false;   // doi thanh true neu phai xoay 2 nac moi an 1 lan

bool          keyDown[10];
unsigned long keyTime[10];
bool          shutdownSent = false;

// ============ HAM GUI TO HOP PHIM ===========
void sendCombo(KeyboardKeycode mod1, KeyboardKeycode mod2, char key) {
  Keyboard.press(mod1);
  Keyboard.press(mod2);
  if (key) Keyboard.press(key);
  delay(30);
  Keyboard.releaseAll();
}

void sendCtrl(char key) {
  Keyboard.press(KEY_LEFT_CTRL);
  Keyboard.press(key);
  delay(30);
  Keyboard.releaseAll();
}

void shutdownPC() {              // Win+X -> U -> U (Windows tieng Anh)
  Keyboard.press(KEY_LEFT_GUI);
  Keyboard.press('x');
  delay(30);
  Keyboard.releaseAll();
  delay(600);
  Keyboard.write('u');
  delay(400);
  Keyboard.write('u');
}

// ============ CHUC NANG TUNG PHIM ===========
void onKeyPress(byte k) {
  switch (k) {
    case 1: sendCombo(KEY_LEFT_CTRL, KEY_LEFT_ALT, 'y'); break;   // YouTube (Coc Coc)
    case 2: sendCombo(KEY_LEFT_CTRL, KEY_LEFT_ALT, 'd'); break;   // Discord
    case 3: sendCombo(KEY_LEFT_CTRL, KEY_LEFT_ALT, 'g'); break;   // Chrome
    case 4: sendCombo(KEY_LEFT_GUI, KEY_LEFT_SHIFT, 's'); break;  // Snipping Tool
    case 5: sendCombo(KEY_LEFT_CTRL, KEY_LEFT_SHIFT, 0); break;   // UniKey bat/tat tieng Viet
    case 6: sendCtrl('c'); break;                                 // Copy
    case 7: sendCtrl('v'); break;                                 // Paste
    case 8: sendCtrl('x'); break;                                 // Cut
    case 9: break;                       // Tat may: phai GIU, xu ly trong loop()
  }
}

// ================ QUET MA TRAN ==============
void scanKeys() {
  for (byte c = 0; c < 5; c++) {
    pinMode(COL_PINS[c], OUTPUT);
    digitalWrite(COL_PINS[c], LOW);
    delayMicroseconds(10);

    for (byte r = 0; r < 2; r++) {
      byte k = KEY_NUM[r][c];
      if (k == 0) continue;
      bool down = (digitalRead(ROW_PINS[r]) == LOW);
      if (down != keyDown[k] && millis() - keyTime[k] > DEBOUNCE_MS) {
        keyDown[k] = down;
        keyTime[k] = millis();
        if (down) onKeyPress(k);
      }
    }
    pinMode(COL_PINS[c], INPUT);   // tha cot
  }
}

// ================== NUM XOAY ================
void readEncoder() {
  static const int8_t TABLE[16] = {0,-1,1,0, 1,0,0,-1, -1,0,0,1, 0,1,-1,0};
  static byte   last = 3;
  static int8_t sum  = 0;

  byte now = (digitalRead(ENC_CLK) << 1) | digitalRead(ENC_DT);
  if (now == last) return;
  sum += TABLE[(last << 2) | now];
  last = now;

  if (now == 3 || (HALF_STEP && now == 0)) {     // num ve nac nghi
    if (sum >= 2)       Consumer.write(MEDIA_VOLUME_UP);
    else if (sum <= -2) Consumer.write(MEDIA_VOLUME_DOWN);
    sum = 0;
  }
}

void readEncoderButton() {
  static bool pressed = false;
  static unsigned long t = 0;
  bool down = (digitalRead(ENC_SW) == LOW);
  if (down != pressed && millis() - t > 30) {
    pressed = down;
    t = millis();
    if (down) Consumer.write(MEDIA_VOLUME_MUTE);
  }
}

// ==================== CHINH =================
void setup() {
  for (byte r = 0; r < 2; r++) pinMode(ROW_PINS[r], INPUT_PULLUP);
  for (byte c = 0; c < 5; c++) pinMode(COL_PINS[c], INPUT);
  pinMode(ENC_CLK, INPUT_PULLUP);
  pinMode(ENC_DT,  INPUT_PULLUP);
  pinMode(ENC_SW,  INPUT_PULLUP);

  Keyboard.begin();
  Consumer.begin();
}

void loop() {
  readEncoder();
  scanKeys();
  readEncoderButton();

  if (keyDown[9] && !shutdownSent && millis() - keyTime[9] >= SHUTDOWN_HOLD_MS) {
    shutdownSent = true;
    shutdownPC();
  }
  if (!keyDown[9]) shutdownSent = false;
}