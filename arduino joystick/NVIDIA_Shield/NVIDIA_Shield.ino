#include <BleCombo.h> 

// === 腳位定義 ===
const int PIN_LED     = 5;   
const int PIN_JOY_X   = 14;  
const int PIN_JOY_Y   = 27;  
const int PIN_JOY_BTN = 33;  // 搖桿按鈕：切換 導航/媒體 模式
const int PIN_ENC_A   = 22;  
const int PIN_ENC_B   = 23;  
const int PIN_ENC_SW  = 21;  // 旋鈕按鈕：靜音
const int PIN_MECH_SW = 15;  // 機械鍵：確定鍵 (Enter)

// === 全域變數 ===
volatile int enc_delta = 0;
volatile bool flag_mute = false;
volatile bool flag_enter = false;
volatile bool isMediaMode = false; // 模式：false=上下左右, true=快進倒退

// === 獨立防彈跳計時器 ===
unsigned long last_mech_ms = 0;
unsigned long last_joy_ms  = 0;
unsigned long last_knob_ms = 0;
const unsigned long DEBOUNCE_DELAY = 150; 

// === 搖桿專用連發延遲 (防止選單失控) ===
unsigned long last_nav_ms = 0;
const unsigned long NAV_SPEED = 250; // 壓住搖桿時，每 250ms 跳一格

// === 搖桿校準變數 ===
int center_x = 2048; 
int center_y = 2048;
const int DEADZONE = 300; // 死區設大一點，防止看電視時輕碰誤觸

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

void IRAM_ATTR isr_enter() {
    unsigned long now = millis();
    if (now - last_mech_ms > DEBOUNCE_DELAY) {
        flag_enter = true;
        last_mech_ms = now;
    }
}

void IRAM_ATTR isr_toggle_mode() {
    unsigned long now = millis();
    if (now - last_joy_ms > DEBOUNCE_DELAY) {
        isMediaMode = !isMediaMode; 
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

    // 開機自動校準 (手不要碰搖桿)
    delay(200); 
    center_x = analogRead(PIN_JOY_X);
    center_y = analogRead(PIN_JOY_Y);
    Serial.printf(">>> 搖桿校準完成！中心點 X: %d, Y: %d\n", center_x, center_y);

    Keyboard.begin();
    Mouse.begin(); // 雖然不用滑鼠了，但保留以防 BleCombo 底層相依

    attachInterrupt(PIN_ENC_A,   isr_encoder,     CHANGE);
    attachInterrupt(PIN_ENC_B,   isr_encoder,     CHANGE);
    attachInterrupt(PIN_ENC_SW,  isr_mute,        FALLING);
    attachInterrupt(PIN_MECH_SW, isr_enter,       FALLING);
    attachInterrupt(PIN_JOY_BTN, isr_toggle_mode, FALLING); 

    Serial.println(">>> Android TV 遙控器模式就緒...");
}

void loop() {
    if (Keyboard.isConnected()) {
        
        // --- 1. LED 指示燈：媒體模式(快閃) / 導航模式(恆亮) ---
        if (isMediaMode) {
            digitalWrite(PIN_LED, (millis() / 120) % 2); 
        } else {
            digitalWrite(PIN_LED, LOW); 
        }

        // --- 2. 搖桿轉換為 TV 方向鍵與媒體鍵 ---
        if (millis() - last_nav_ms > NAV_SPEED) {
            int rx = analogRead(PIN_JOY_X);
            int ry = analogRead(PIN_JOY_Y);
            bool isMoved = false;

            if (isMediaMode) {
                // === 影片快進/倒退模式 ===
                // 根據你之前的實體方向，(center_x - rx) > 0 是往右推
                if (rx < center_x - DEADZONE) { 
                    Keyboard.write(KEY_MEDIA_NEXT_TRACK); // 往右：下一首/快進
                    isMoved = true; 
                    Serial.println("➜ 影片：快進");
                } 
                else if (rx > center_x + DEADZONE) { 
                    Keyboard.write(KEY_MEDIA_PREVIOUS_TRACK); // 往左：上一首/倒退
                    isMoved = true; 
                    Serial.println("➜ 影片：倒退");
                }
                
                // 加碼功能：在媒體模式上下推，變成暫停/播放
                if (ry < center_y - DEADZONE || ry > center_y + DEADZONE) {
                    Keyboard.write(KEY_MEDIA_PLAY_PAUSE);
                    isMoved = true;
                    Serial.println("➜ 影片：播放/暫停");
                    delay(300); // 暫停鍵多給一點防連發延遲
                }
            } 
            else {
                // === 電視選單導航模式 (模擬上下左右鍵) ===
                if (rx < center_x - DEADZONE) { Keyboard.write(KEY_RIGHT_ARROW); isMoved = true; }
                else if (rx > center_x + DEADZONE) { Keyboard.write(KEY_LEFT_ARROW); isMoved = true; }

                if (ry < center_y - DEADZONE) { Keyboard.write(KEY_DOWN_ARROW); isMoved = true; }
                else if (ry > center_y + DEADZONE) { Keyboard.write(KEY_UP_ARROW); isMoved = true; }
            }

            // 如果有觸發方向鍵，更新計時器以控制下一格跳動的速度
            if (isMoved) {
                last_nav_ms = millis();
            }
        }

        // --- 3. 機械鍵：確定鍵 (Enter) ---
        if (flag_enter) {
            Keyboard.write(KEY_RETURN);
            Serial.println("➜ 機械鍵：確定 (Enter)");
            flag_enter = false;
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
            Keyboard.write(KEY_ESC);  // 將 MUTE 改成 ESC (Android TV 的預設返回鍵)
            Serial.println("➜ 執行：返回 (Back)");
            flag_mute = false;
        }
    } 
    else {
        digitalWrite(PIN_LED, (millis() / 800) % 2); 
    }
    
    delay(10); 
}