#include <Arduino.h>
#include <Wire.h>
#include <U8g2lib.h>
#include <MPU9250.h>
#include <WM8978.h>
#include "config.h"


// Инициализация контроллера SH1106 по аппаратному I2C
U8G2_SH1106_128X64_NONAME_F_HW_I2C u8g2(U8G2_R0, /* reset=*/ U8X8_PIN_NONE);

void setup() {
    Serial.begin(115200);
    
    // Инициализируем общую шину I2C на нужных пинах
    Wire.begin(I2C_SDA, I2C_SCL);
    
    u8g2.begin();
    u8g2.clearBuffer();
    u8g2.setFont(u8g2_font_ncenB08_tr);
    u8g2.drawStr(0, 20, "TTGO T-Audio Ready!");
    u8g2.drawStr(0, 40, "Display: SH1106 OK");
    u8g2.sendBuffer();

    // Инициализация аудиокодека WM8978
    if (dac.init()) {
        u8g2.drawStr(0, 32, "WM8978: OK");
        dac.setSPKvol(40); // Громкость динамика (0..63)
        dac.setHPvol(40, 40); // Громкость наушников
    } else {
        u8g2.drawStr(0, 32, "WM8978: ERR");
    }

    // Инициализация MPU-9250 (адрес 0x68)
    if (mpu.setup(0x68)) {
        u8g2.drawStr(0, 49, "MPU9250: OK");
    } else {
        u8g2.drawStr(0, 49, "MPU9250: ERR");
    }

}

void loop() {
    if (mpu.update()) {
        // Здесь можно считывать углы наклона (mpu.getPitch(), mpu.getRoll())
        // и выводить данные на OLED-экран или управлять громкостью/светодиодами
    }
// Основной цикл программы
}
