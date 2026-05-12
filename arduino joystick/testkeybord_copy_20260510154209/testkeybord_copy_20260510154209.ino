#include <BleCombo.h> 

// === 腳位定義 ===
const int PIN_LED     = 5;   
const int PIN_JOY_X   = 14;  
const int PIN_JOY_Y   = 27;  
const int PIN_JOY_BTN = 33;  // 搖桿按鈕：切換模式
const int PIN_ENC_A   = 22;  
const int PIN_ENC_B   = 23;  
const int PIN_ENC_SW  = 21;  // 旋鈕按鈕：靜音
const int PIN_MECH_SW = 15;  // 機械鍵：滑鼠左鍵

// === 全域變數 ===
volatile int enc_delta = 0;
volatile bool flag_mute = false;
volatile bool flag_left_click = false;
volatile bool isScrollMode = false;

// === 獨立防彈跳計時器 (互相不干擾) ===
unsigned long last_mech_ms = 0;
unsigned long last_joy_ms  = 0;
unsigned long last_knob_ms = 0;
const unsigned long DEBOUNCE_DELAY = 150; 

// === 搖桿校準變數 ===
int center_x = 2048; 
int center_y = 2048;
const int DEADZONE = 250; // 擴大死區，抵抗彈簧老化與雜訊

// 旋鈕狀態表
const int8_t enc_table[16] = {0, -1, +1, 0, +1, 0, 0, -1, -1, 0, 0, +1, 0, +1, -1, 0};

// === 中斷服務程式 (ISR) ===
void IRAM_ATTR isr_encoder() {
    static uint8_t prev = 0;
    uint8_t now = (digitalRead(PIN_ENC_A) << 1) | digitalRead(PIN_ENC_B);
    int8_t mv = enc_table[((prev & 3) << 2) | (now & 3)];
    if (mv) enc_delta += mv;
    prev = now;
}

void IRAM_ATTR isr_mute() {
    unsigned long now = millis();
    if (now - last_knob_ms > DEBOUNCE_DELAY) {
        flag_mute = true;
        last_knob_ms = now;
    }
}

void IRAM_ATTR isr_left_click() {
    unsigned long now = millis();
    if (now - last_mech_ms > DEBOUNCE_DELAY) {
        flag_left_click = true;
        last_mech_ms = now;
    }
}

void IRAM_ATTR isr_toggle_mode() {
    unsigned long now = millis();
    if (now - last_joy_ms > DEBOUNCE_DELAY) {
        isScrollMode = !isScrollMode; 
        last_joy_ms = now;
    }
}

void setup() {
    Serial.begin(115200);
    
    pinMode(PIN_LED, OUTPUT);
    pinMode(PIN_JOY_BTN, INPUT_PULLUP);
    pinMode(PIN_ENC_A,   INPUT_PULLUP);
    pinMode(PIN_ENC_B,   INPUT_PULLUP);
    pinMode(PIN_ENC_SW,  INPUT_PULLUP);
    pinMode(PIN_MECH_SW, INPUT_PULLUP);

    // === 搖桿開機自動校準 ===
    // ⚠️ 注意：給電開機的瞬間，手不要碰搖桿！
    delay(200); 
    center_x = analogRead(PIN_JOY_X);
    center_y = analogRead(PIN_JOY_Y);
    Serial.printf(">>> 搖桿校準完成！中心點 X: %d, Y: %d\n", center_x, center_y);

    // 啟動藍牙服務
    Keyboard.begin();
    Mouse.begin();

    // 綁定中斷
    attachInterrupt(PIN_ENC_A,   isr_encoder,     CHANGE);
    attachInterrupt(PIN_ENC_B,   isr_encoder,     CHANGE);
    attachInterrupt(PIN_ENC_SW,  isr_mute,        FALLING);
    attachInterrupt(PIN_MECH_SW, isr_left_click,  FALLING);
    attachInterrupt(PIN_JOY_BTN, isr_toggle_mode, FALLING); 

    Serial.println(">>> 系統初始化完成，等待 Win 11 配對...");
}

void loop() {
    if (Keyboard.isConnected()) {
        
        // --- 1. LED 指示燈 ---
        if (isScrollMode) {
            digitalWrite(PIN_LED, (millis() / 120) % 2); 
        } else {
            digitalWrite(PIN_LED, LOW); 
        }

        // --- 2. 搖桿與滾輪邏輯 (靈敏度已調低) ---
        int rx = analogRead(PIN_JOY_X);
        int ry = analogRead(PIN_JOY_Y);

        if (isScrollMode) {
            // === 滾輪模式 (除數從 600 改為 900，數值越大滾越慢) ===
            int wheelY = (ry - center_y) / 900; 
            int wheelX = (center_x - rx) / 900; 

            bool doScroll = false;
            if (abs(ry - center_y) > DEADZONE) { doScroll = true; } else { wheelY = 0; }
            if (abs(rx - center_x) > DEADZONE) { doScroll = true; } else { wheelX = 0; }

            if (doScroll) {
                Mouse.move(0, 0, wheelY, wheelX);
                delay(15); 
            }
        } 
        else {
            // === 滑鼠模式 (除數從 200 改為 400，數值越大游標越慢) ===
            int dx = (center_x - rx) / 400; 
            int dy = (center_y - ry) / 400;
            
            if (abs(rx - center_x) > DEADZONE || abs(ry - center_y) > DEADZONE) {
                Mouse.move(dx, dy);
            }
        }

        // --- 3. 機械鍵：滑鼠左鍵 ---
        if (flag_left_click) {
            Mouse.click(MOUSE_LEFT);
            flag_left_click = false;
        }

        // --- 4. 旋鈕音量與靜音 ---
        if (abs(enc_delta) >= 4) {
            int8_t clicks = enc_delta / 4;
            noInterrupts(); enc_delta %= 4; interrupts();
            for(int i = 0; i < abs(clicks); i++) {
                Keyboard.write(clicks > 0 ? KEY_MEDIA_VOLUME_UP : KEY_MEDIA_VOLUME_DOWN);
            }
        }
        
        if (flag_mute) {
            Keyboard.write(KEY_MEDIA_MUTE);
            flag_mute = false;
        }
    } 
    else {
        digitalWrite(PIN_LED, (millis() / 800) % 2); 
    }
    
    delay(10); 
}