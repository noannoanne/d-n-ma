/*
================================================================================
  MINIPAD 9 STUDIO — FIRMWARE ĐỒNG BỘ WEB APP (USB HID + WEB SERIAL + EEPROM)
================================================================================
  Phần cứng : Arduino Pro Micro (ATmega32U4 5V/16MHz) + 9 Switch + 9 Diode 1N4148 + KY-040
  Arduino IDE:
    1. Cài thư viện: HID-Project (tác giả NicoHood) trong Library Manager
    2. Chọn Board  : Tools -> Board -> Arduino AVR Boards -> Arduino Leonardo
    3. Chọn Port   : Tools -> Port  -> Cổng COM của Pro Micro
    4. Bấm Upload (chỉ cần nạp 1 lần duy nhất)

  Sơ đồ đấu nối (khớp 100% với bản vẽ của bạn):
    - Hàng trên (K1..K4) : chân A2
    - Hàng dưới (K5..K9) : chân A1
    - 5 Cột (trái->phải) : chân 9, 8, 7, 6, 5
    - 9 Diode 1N4148     : vạch đen quay XUỐNG về phía dây cột (D5..D9), kể cả K9
    - Núm xoay KY-040    : CLK -> 2, DT -> 3, SW -> 4, (+) -> VCC, GND -> GND
      (Nếu chân 2, 3 không nhận encoder: đổi ENC_CLK = 14, ENC_DT = 15 bên dưới)

  Tính năng nổi bật:
    - Lưu cấu hình 2 Layer (24 ô: 9 phím + 3 thao tác núm xoay) vào EEPROM (1KB)
    - Rút cắm sang máy khác vẫn giữ nguyên phím, không cần mở Web App
    - Tùy chỉnh trực tiếp qua trình duyệt Chrome/Edge bằng file MiniPad9_Studio.html
    - Hỗ trợ 6 loại hành động: Không gán, Tổ hợp phím, Media/Hệ thống,
      Chuỗi văn bản, Mở App/Web (Win+R), Đặc biệt (Đổi Layer, Giữ tắt máy, Khóa màn hình...)
    - Nhấn giữ núm xoay KY-040 3 giây để tự mở link Web cấu hình (nếu đã cài URL)
================================================================================
*/

#include <HID-Project.h>
#include <EEPROM.h>
#include <stddef.h>

// ===================== CẤU HÌNH CHÂN KẾT NỐI =====================
const byte ROW_PINS[2] = {A2, A1};        // A2: hàng trên, A1: hàng dưới
const byte COL_PINS[5] = {9, 8, 7, 6, 5}; // Cột từ trái sang phải

const byte ENC_CLK = 2;   // Nếu chân 2, 3 không nhận -> đổi thành 14
const byte ENC_DT  = 3;   // Nếu chân 2, 3 không nhận -> đổi thành 15
const byte ENC_SW  = 4;

// Bản đồ ma trận -> chỉ số Slot (0..8 là K1..K9, 255 là ô trống)
const byte KEY_SLOT[2][5] = {
  {0, 1, 2, 3, 255},      // Hàng trên: K1, K2, K3, K4
  {4, 5, 6, 7, 8}         // Hàng dưới: K5, K6, K7, K8, K9
};

// Chỉ số Slot cho núm xoay KY-040
const byte SLOT_ENC_CCW = 9;   // Xoay trái
const byte SLOT_ENC_CW  = 10;  // Xoay phải
const byte SLOT_ENC_SW  = 11;  // Nhấn núm

const byte NUM_LAYERS = 2;
const byte NUM_SLOTS  = 12;

// ===================== ĐỊNH NGHĨA HÀNH ĐỘNG =====================
enum ActionType : uint8_t {
  ACT_NONE    = 0,  // Không gán
  ACT_COMBO   = 1,  // Tổ hợp phím (mod + USB HID Usage ID)
  ACT_MEDIA   = 2,  // Media / Hệ thống
  ACT_TEXT    = 3,  // Gõ chuỗi văn bản
  ACT_RUN     = 4,  // Mở App / Web qua Win+R
  ACT_SPECIAL = 5   // Hành động đặc biệt
};

// Bitmask phím bổ trợ (Modifiers)
const uint8_t MOD_CTRL  = 0x01;
const uint8_t MOD_SHIFT = 0x02;
const uint8_t MOD_ALT   = 0x04;
const uint8_t MOD_WIN   = 0x08;

// Mã hành động đặc biệt (ACT_SPECIAL)
const uint8_t SPEC_TOGGLE_LAYER = 1;  // Chuyển Layer 1 <-> Layer 2
const uint8_t SPEC_SHUTDOWN     = 2;  // Giữ phím để tắt máy (Win+X -> U -> U)
const uint8_t SPEC_OPEN_WEB     = 3;  // Mở URL Web cấu hình
const uint8_t SPEC_LOCK_PC      = 4;  // Khóa màn hình (Win+L)
const uint8_t SPEC_SLEEP_PC     = 5;  // Ngủ máy (Win+X -> U -> S)

// ===================== CẤU TRÚC LƯU EEPROM =====================
// Tổng kích thước: 64 + 24 * 36 = 928 bytes (vừa đẹp trong 1024B EEPROM ATmega32U4)
const uint16_t CFG_MAGIC   = 0x4D39;  // 'M9'
const uint8_t  CFG_VERSION = 2;
const uint8_t  TEXT_MAX    = 32;      // Tối đa 32 ký tự cho chuỗi / lệnh mở app
const uint8_t  URL_MAX     = 56;      // Tối đa 56 ký tự cho link Web cấu hình

struct SlotConfig {
  uint8_t type;
  uint8_t mod;
  uint8_t key;
  char    text[TEXT_MAX + 1];
};

struct MiniPadConfig {
  uint16_t   magic;
  uint8_t    version;
  uint8_t    halfStep;        // 0 = Full-step, 1 = Half-step
  uint16_t   shutdownHoldMs;  // Thời gian giữ phím tắt máy (ms)
  uint8_t    checksum;
  char       webUrl[URL_MAX + 1];
  SlotConfig slots[NUM_LAYERS][NUM_SLOTS];
};

MiniPadConfig cfg;

// ===================== BIẾN TRẠNG THÁI RUNTIME =====================
const unsigned long DEBOUNCE_MS      = 12;
const unsigned long ENC_WEB_HOLD_MS  = 2800; // Giữ núm xoay ~2.8s để mở Web URL

byte          activeLayer = 0;       // 0 = Layer 1, 1 = Layer 2
bool          keyDown[9]  = {false};
unsigned long keyTime[9]  = {0};
bool          holdFired[9] = {false};

bool          encBtnDown     = false;
unsigned long encBtnTime     = 0;
bool          encHoldFired   = false;

// Bộ đệm nhận lệnh Serial (dùng char[] tĩnh để tiết kiệm SRAM)
char rxBuf[112];
byte rxLen = 0;

// ===================== HÀM HỖ TRỢ EEPROM =====================
uint8_t calcChecksum(const MiniPadConfig &c) {
  const uint8_t *p = (const uint8_t *)&c;
  uint8_t sum = 0x5A;
  for (size_t i = 0; i < sizeof(MiniPadConfig); i++) {
    // Bỏ qua chính byte checksum
    if (i == offsetof(MiniPadConfig, checksum)) continue;
    sum ^= p[i];
    sum = (uint8_t)((sum << 1) | (sum >> 7));
  }
  return sum;
}

void setSlot(byte layer, byte slot, uint8_t type, uint8_t mod, uint8_t key, const char *txt) {
  if (layer >= NUM_LAYERS || slot >= NUM_SLOTS) return;
  SlotConfig &s = cfg.slots[layer][slot];
  s.type = type;
  s.mod  = mod;
  s.key  = key;
  memset(s.text, 0, sizeof(s.text));
  if (txt != nullptr) {
    strncpy(s.text, txt, TEXT_MAX);
    s.text[TEXT_MAX] = '\0';
  }
}

void loadDefaults() {
  memset(&cfg, 0, sizeof(cfg));
  cfg.magic          = CFG_MAGIC;
  cfg.version        = CFG_VERSION;
  cfg.halfStep       = 0;
  cfg.shutdownHoldMs = 2000;
  cfg.webUrl[0]      = '\0';

  // ----- LAYER 1 (Chính — khớp cấu hình mặc định ban đầu của bạn) -----
  setSlot(0, 0, ACT_COMBO,   MOD_CTRL | MOD_ALT,   28, ""); // K1: Ctrl+Alt+Y (YouTube)
  setSlot(0, 1, ACT_COMBO,   MOD_CTRL | MOD_ALT,    7, ""); // K2: Ctrl+Alt+D (Discord)
  setSlot(0, 2, ACT_COMBO,   MOD_CTRL | MOD_ALT,   10, ""); // K3: Ctrl+Alt+G (Chrome)
  setSlot(0, 3, ACT_COMBO,   MOD_WIN  | MOD_SHIFT, 22, ""); // K4: Win+Shift+S (Snipping)
  setSlot(0, 4, ACT_COMBO,   MOD_CTRL | MOD_SHIFT,  0, ""); // K5: Ctrl+Shift (UniKey)
  setSlot(0, 5, ACT_COMBO,   MOD_CTRL,              6, ""); // K6: Ctrl+C (Copy)
  setSlot(0, 6, ACT_COMBO,   MOD_CTRL,             25, ""); // K7: Ctrl+V (Paste)
  setSlot(0, 7, ACT_COMBO,   MOD_CTRL,             27, ""); // K8: Ctrl+X (Cut)
  setSlot(0, 8, ACT_SPECIAL, 0,         SPEC_SHUTDOWN, ""); // K9: Giữ 2s tắt máy
  setSlot(0, 9,  ACT_MEDIA,  0, 2, "");                     // Xoay trái: Vol -
  setSlot(0, 10, ACT_MEDIA,  0, 1, "");                     // Xoay phải: Vol +
  setSlot(0, 11, ACT_MEDIA,  0, 3, "");                     // Nhấn núm : Mute

  // ----- LAYER 2 (Phụ — Media, Điều hướng & Tiện ích) -----
  setSlot(1, 0, ACT_MEDIA,   0, 4, "");                     // K1: Play / Pause
  setSlot(1, 1, ACT_MEDIA,   0, 6, "");                     // K2: Bài trước
  setSlot(1, 2, ACT_MEDIA,   0, 5, "");                     // K3: Bài kế tiếp
  setSlot(1, 3, ACT_COMBO,   MOD_CTRL, 29, "");             // K4: Ctrl+Z (Undo)
  setSlot(1, 4, ACT_COMBO,   MOD_CTRL, 28, "");             // K5: Ctrl+Y (Redo)
  setSlot(1, 5, ACT_COMBO,   MOD_ALT,  43, "");             // K6: Alt+Tab
  setSlot(1, 6, ACT_COMBO,   MOD_WIN,   7, "");             // K7: Win+D (Desktop)
  setSlot(1, 7, ACT_RUN,     0,  0, "calc");                // K8: Mở Calculator
  setSlot(1, 8, ACT_SPECIAL, 0, SPEC_TOGGLE_LAYER, "");     // K9: Quay về Layer 1
  setSlot(1, 9,  ACT_COMBO,  MOD_CTRL, 45, "");             // Xoay trái: Ctrl + - (Thu nhỏ)
  setSlot(1, 10, ACT_COMBO,  MOD_CTRL, 46, "");             // Xoay phải: Ctrl + = (Phóng to)
  setSlot(1, 11, ACT_SPECIAL, 0, SPEC_TOGGLE_LAYER, "");    // Nhấn núm : Chuyển Layer
}

void saveConfigToEEPROM() {
  cfg.magic    = CFG_MAGIC;
  cfg.version  = CFG_VERSION;
  cfg.checksum = calcChecksum(cfg);
  EEPROM.put(0, cfg);
}

void loadConfigFromEEPROM() {
  EEPROM.get(0, cfg);
  if (cfg.magic != CFG_MAGIC || cfg.version != CFG_VERSION || cfg.checksum != calcChecksum(cfg)) {
    loadDefaults();
    saveConfigToEEPROM();
  }
  if (cfg.shutdownHoldMs < 300 || cfg.shutdownHoldMs > 10000) {
    cfg.shutdownHoldMs = 2000;
  }
  cfg.webUrl[URL_MAX] = '\0';
  for (byte l = 0; l < NUM_LAYERS; l++) {
    for (byte s = 0; s < NUM_SLOTS; s++) {
      cfg.slots[l][s].text[TEXT_MAX] = '\0';
    }
  }
}

// ===================== GỬI SỰ KIỆN LIVE LÊN WEB =====================
// Chỉ gửi khi cổng Serial đang được mở và bộ đệm còn trống để không bao giờ gây đơ mạch
void emitKeyEvent(byte slot, byte state) {
  if (Serial && Serial.availableForWrite() >= 24) {
    Serial.print(F("EVT|KEY|"));
    Serial.print(activeLayer);
    Serial.print('|');
    Serial.print(slot);
    Serial.print('|');
    Serial.println(state);
  }
}

void emitLayerEvent() {
  if (Serial && Serial.availableForWrite() >= 20) {
    Serial.print(F("EVT|LAYER|"));
    Serial.println(activeLayer);
  }
}

// ===================== THỰC THI HÀNH ĐỘNG HID =====================
void executeCombo(uint8_t mod, uint8_t key) {
  if (mod & MOD_CTRL)  Keyboard.press(KEY_LEFT_CTRL);
  if (mod & MOD_SHIFT) Keyboard.press(KEY_LEFT_SHIFT);
  if (mod & MOD_ALT)   Keyboard.press(KEY_LEFT_ALT);
  if (mod & MOD_WIN)   Keyboard.press(KEY_LEFT_GUI);
  if (key > 0)         Keyboard.press((KeyboardKeycode)key);
  delay(25);
  Keyboard.releaseAll();
}

void executeMedia(uint8_t mediaId) {
  switch (mediaId) {
    case 1:  Consumer.write(MEDIA_VOLUME_UP);           break;
    case 2:  Consumer.write(MEDIA_VOLUME_DOWN);         break;
    case 3:  Consumer.write(MEDIA_VOLUME_MUTE);         break;
    case 4:  Consumer.write(MEDIA_PLAY_PAUSE);          break;
    case 5:  Consumer.write(MEDIA_NEXT);                break;
    case 6:  Consumer.write(MEDIA_PREVIOUS);            break;
    case 7:  Consumer.write(MEDIA_STOP);                break;
    case 8:  Consumer.write((ConsumerKeycode)0x006F);   break; // Độ sáng +
    case 9:  Consumer.write((ConsumerKeycode)0x0070);   break; // Độ sáng -
    case 10: Consumer.write((ConsumerKeycode)0x0192);   break; // Calculator
    case 11: Consumer.write((ConsumerKeycode)0x0194);   break; // File Explorer
    case 12: Consumer.write((ConsumerKeycode)0x0223);   break; // Trình duyệt (Home)
  }
}

void executeRunCommand(const char *cmd) {
  if (cmd == nullptr || cmd[0] == '\0') return;
  Keyboard.press(KEY_LEFT_GUI);
  Keyboard.press('r');
  delay(30);
  Keyboard.releaseAll();
  delay(240);
  Keyboard.print(cmd);
  delay(40);
  Keyboard.write(KEY_ENTER);
}

void executeShutdownPC() {
  // Win+X -> U -> U (Windows tiếng Anh)
  Keyboard.press(KEY_LEFT_GUI);
  Keyboard.press('x');
  delay(30);
  Keyboard.releaseAll();
  delay(600);
  Keyboard.write('u');
  delay(400);
  Keyboard.write('u');
}

void executeSleepPC() {
  // Win+X -> U -> S (Windows tiếng Anh)
  Keyboard.press(KEY_LEFT_GUI);
  Keyboard.press('x');
  delay(30);
  Keyboard.releaseAll();
  delay(600);
  Keyboard.write('u');
  delay(400);
  Keyboard.write('s');
}

void executeSpecialImmediate(uint8_t specId) {
  switch (specId) {
    case SPEC_TOGGLE_LAYER:
      activeLayer = (activeLayer == 0) ? 1 : 0;
      emitLayerEvent();
      break;
    case SPEC_OPEN_WEB:
      if (cfg.webUrl[0] != '\0') executeRunCommand(cfg.webUrl);
      break;
    case SPEC_LOCK_PC:
      Keyboard.press(KEY_LEFT_GUI);
      Keyboard.press('l');
      delay(30);
      Keyboard.releaseAll();
      break;
    case SPEC_SLEEP_PC:
      executeSleepPC();
      break;
    case SPEC_SHUTDOWN:
      // Xử lý bằng nhấn giữ trong loop() để tránh bấm nhầm
      break;
  }
}

void triggerSlot(byte slot) {
  if (slot >= NUM_SLOTS) return;
  const SlotConfig &s = cfg.slots[activeLayer][slot];
  switch (s.type) {
    case ACT_NONE:
      break;
    case ACT_COMBO:
      executeCombo(s.mod, s.key);
      break;
    case ACT_MEDIA:
      executeMedia(s.key);
      break;
    case ACT_TEXT:
      if (s.text[0] != '\0') Keyboard.print(s.text);
      break;
    case ACT_RUN:
      executeRunCommand(s.text);
      break;
    case ACT_SPECIAL:
      executeSpecialImmediate(s.key);
      break;
  }
}

// ===================== QUÉT MA TRẬN 9 PHÍM =====================
void scanKeys() {
  for (byte c = 0; c < 5; c++) {
    pinMode(COL_PINS[c], OUTPUT);
    digitalWrite(COL_PINS[c], LOW);
    delayMicroseconds(10);

    for (byte r = 0; r < 2; r++) {
      byte slot = KEY_SLOT[r][c];
      if (slot == 255) continue;

      bool down = (digitalRead(ROW_PINS[r]) == LOW);
      unsigned long now = millis();

      if (down != keyDown[slot] && (now - keyTime[slot] > DEBOUNCE_MS)) {
        keyDown[slot] = down;
        keyTime[slot] = now;
        emitKeyEvent(slot, down ? 1 : 0);

        if (down) {
          holdFired[slot] = false;
          // Nếu không phải phím giữ tắt máy thì kích hoạt ngay khi nhấn
          const SlotConfig &s = cfg.slots[activeLayer][slot];
          if (!(s.type == ACT_SPECIAL && s.key == SPEC_SHUTDOWN)) {
            triggerSlot(slot);
          }
        }
      }
    }
    pinMode(COL_PINS[c], INPUT); // Thả cột về trạng thái trở kháng cao
  }

  // Kiểm tra các phím đang giữ cho hành động SPEC_SHUTDOWN
  unsigned long now = millis();
  for (byte slot = 0; slot < 9; slot++) {
    if (keyDown[slot] && !holdFired[slot]) {
      const SlotConfig &s = cfg.slots[activeLayer][slot];
      if (s.type == ACT_SPECIAL && s.key == SPEC_SHUTDOWN) {
        if (now - keyTime[slot] >= cfg.shutdownHoldMs) {
          holdFired[slot] = true;
          executeShutdownPC();
        }
      }
    }
  }
}

// ===================== ĐỌC NÚM XOAY KY-040 =====================
void readEncoder() {
  static const int8_t TABLE[16] = {
     0, -1,  1,  0,
     1,  0,  0, -1,
    -1,  0,  0,  1,
     0,  1, -1,  0
  };
  static byte   last = 3;
  static int8_t sum  = 0;

  byte now = (digitalRead(ENC_CLK) << 1) | digitalRead(ENC_DT);
  if (now == last) return;
  sum += TABLE[(last << 2) | now];
  last = now;

  if (now == 3 || (cfg.halfStep && now == 0)) {
    if (sum >= 2) {
      emitKeyEvent(SLOT_ENC_CW, 1);
      triggerSlot(SLOT_ENC_CW);
    } else if (sum <= -2) {
      emitKeyEvent(SLOT_ENC_CCW, 1);
      triggerSlot(SLOT_ENC_CCW);
    }
    sum = 0;
  }
}

void readEncoderButton() {
  bool down = (digitalRead(ENC_SW) == LOW);
  unsigned long now = millis();

  if (down != encBtnDown && (now - encBtnTime > 30)) {
    encBtnDown = down;
    encBtnTime = now;
    emitKeyEvent(SLOT_ENC_SW, down ? 1 : 0);

    if (down) {
      encHoldFired = false;
      // Nếu không cấu hình Web URL thì kích hoạt ngay khi nhấn để phản hồi tức thì
      if (cfg.webUrl[0] == '\0') {
        const SlotConfig &s = cfg.slots[activeLayer][SLOT_ENC_SW];
        if (!(s.type == ACT_SPECIAL && s.key == SPEC_SHUTDOWN)) {
          triggerSlot(SLOT_ENC_SW);
        }
      }
    } else {
      // Nếu có Web URL: nhấn ngắn (< 2.8s) thực hiện chức năng bình thường
      if (cfg.webUrl[0] != '\0' && !encHoldFired) {
        triggerSlot(SLOT_ENC_SW);
      }
    }
  }

  // Giữ núm xoay >= 2.8 giây -> tự động mở link Web cấu hình (nếu đã nhập URL)
  if (encBtnDown && !encHoldFired && cfg.webUrl[0] != '\0') {
    if (now - encBtnTime >= ENC_WEB_HOLD_MS) {
      encHoldFired = true;
      executeRunCommand(cfg.webUrl);
    }
  }
}

// ===================== GIAO THỨC WEB SERIAL =====================
void sendFullConfig() {
  Serial.print(F("OPT|"));
  Serial.print(cfg.halfStep);
  Serial.print('|');
  Serial.print(cfg.shutdownHoldMs);
  Serial.print('|');
  Serial.print(activeLayer);
  Serial.print('|');
  Serial.println(cfg.webUrl);

  for (byte l = 0; l < NUM_LAYERS; l++) {
    for (byte s = 0; s < NUM_SLOTS; s++) {
      const SlotConfig &sc = cfg.slots[l][s];
      Serial.print(F("SLOT|"));
      Serial.print(l);
      Serial.print('|');
      Serial.print(s);
      Serial.print('|');
      Serial.print(sc.type);
      Serial.print('|');
      Serial.print(sc.mod);
      Serial.print('|');
      Serial.print(sc.key);
      Serial.print('|');
      Serial.println(sc.text);
    }
  }
  Serial.println(F("ENDCFG"));
}

// Tách token tiếp theo bằng dấu '|'
char *nextField(char **strPtr) {
  if (*strPtr == nullptr) return nullptr;
  char *start = *strPtr;
  char *sep = strchr(start, '|');
  if (sep != nullptr) {
    *sep = '\0';
    *strPtr = sep + 1;
  } else {
    *strPtr = nullptr;
  }
  return start;
}

void processSerialLine(char *line) {
  if (line[0] == '\0') return;

  if (strcmp(line, "PING") == 0) {
    Serial.println(F("PONG|MINIPAD9|v2"));
    return;
  }

  if (strcmp(line, "GETCFG") == 0) {
    sendFullConfig();
    return;
  }

  if (strcmp(line, "SAVE") == 0) {
    saveConfigToEEPROM();
    Serial.println(F("OK|SAVE"));
    return;
  }

  if (strcmp(line, "RESET") == 0) {
    loadDefaults();
    saveConfigToEEPROM();
    activeLayer = 0;
    Serial.println(F("OK|RESET"));
    return;
  }

  // SET|<layer>|<slot>|<type>|<mod>|<key>|<text>
  if (strncmp(line, "SET|", 4) == 0) {
    char *p = line + 4;
    char *fLayer = nextField(&p);
    char *fSlot  = nextField(&p);
    char *fType  = nextField(&p);
    char *fMod   = nextField(&p);
    char *fKey   = nextField(&p);
    char *fText  = p; // Phần còn lại là text (có thể rỗng)

    if (fLayer && fSlot && fType && fMod && fKey) {
      byte l = (byte)atoi(fLayer);
      byte s = (byte)atoi(fSlot);
      byte t = (byte)atoi(fType);
      byte m = (byte)atoi(fMod);
      byte k = (byte)atoi(fKey);
      if (l < NUM_LAYERS && s < NUM_SLOTS) {
        setSlot(l, s, t, m, k, (fText != nullptr) ? fText : "");
        Serial.print(F("OK|SET|"));
        Serial.print(l);
        Serial.print('|');
        Serial.println(s);
        return;
      }
    }
    Serial.println(F("ERR|SET"));
    return;
  }

  // SETOPT|<halfStep>|<shutdownHoldMs>|<webUrl>
  if (strncmp(line, "SETOPT|", 7) == 0) {
    char *p = line + 7;
    char *fHalf = nextField(&p);
    char *fHold = nextField(&p);
    char *fUrl  = p;

    if (fHalf && fHold) {
      cfg.halfStep = (atoi(fHalf) != 0) ? 1 : 0;
      long holdVal = atol(fHold);
      if (holdVal < 300)   holdVal = 300;
      if (holdVal > 10000) holdVal = 10000;
      cfg.shutdownHoldMs = (uint16_t)holdVal;

      memset(cfg.webUrl, 0, sizeof(cfg.webUrl));
      if (fUrl != nullptr) {
        strncpy(cfg.webUrl, fUrl, URL_MAX);
        cfg.webUrl[URL_MAX] = '\0';
      }
      Serial.println(F("OK|SETOPT"));
      return;
    }
    Serial.println(F("ERR|SETOPT"));
    return;
  }

  // SETLAYER|<layer>
  if (strncmp(line, "SETLAYER|", 9) == 0) {
    byte l = (byte)atoi(line + 9);
    if (l < NUM_LAYERS) {
      activeLayer = l;
      emitLayerEvent();
      Serial.print(F("OK|SETLAYER|"));
      Serial.println(activeLayer);
      return;
    }
    Serial.println(F("ERR|SETLAYER"));
    return;
  }

  Serial.println(F("ERR|UNKNOWN"));
}

void readSerialCommands() {
  while (Serial.available() > 0) {
    char ch = (char)Serial.read();
    if (ch == '\r') continue;
    if (ch == '\n') {
      rxBuf[rxLen] = '\0';
      processSerialLine(rxBuf);
      rxLen = 0;
    } else if (rxLen < sizeof(rxBuf) - 1) {
      rxBuf[rxLen++] = ch;
    }
  }
}

// ===================== CHƯƠNG TRÌNH CHÍNH =====================
void setup() {
  for (byte r = 0; r < 2; r++) pinMode(ROW_PINS[r], INPUT_PULLUP);
  for (byte c = 0; c < 5; c++) pinMode(COL_PINS[c], INPUT);
  pinMode(ENC_CLK, INPUT_PULLUP);
  pinMode(ENC_DT,  INPUT_PULLUP);
  pinMode(ENC_SW,  INPUT_PULLUP);

  loadConfigFromEEPROM();

  Serial.begin(115200);
  Keyboard.begin();
  Consumer.begin();
}

void loop() {
  readEncoder();
  scanKeys();
  readEncoderButton();
  readSerialCommands();
}
