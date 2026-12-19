/*
 * TTGO T-Audio - прошивка-заготовка (Этап 0).
 *
 * Назначение:
 *   1. Проверить, что все библиотеки проекта компилируются и линкуются
 *      вместе без ошибок (все они подключены и объекты создаются).
 *   2. Отладка через Serial/printf (до поступления ESP-PROG).
 *   3. Процедура проверки ДВУХ шин I2C (сканер адресов 1..127) с выводом
 *      результата в окно отладки:
 *        - внутренняя шина платы (SDA=IO19, SCL=IO18): аудиокодек WM8978
 *          (0x1A) и IMU MPU-9250 (0x69);
 *        - шина разъёма JP2 (SDA=IO23, SCL=IO5): внешний дисплей SH1106
 *          (0x3C).
 *      Магнитометр AK8963 (0x0C) находится внутри MPU-9250 и на внешней
 *      шине не отвечает, пока не включён bypass.
 *
 * Инициализация аудио/кнопок/FastLED намеренно не выполняется - она
 * добавляется на следующих шагах. Дисплей выводится тестовой надписью
 * для подтверждения второй шины I2C.
 *
 * Библиотеки:
 *   - U8g2            -> дисплей SH1106 128x64 (I2C)
 *   - WM8978          -> аудиокодек (I2C)
 *   - EasyButton      -> 3 кнопки корпуса (локальная lib/, пропатчен Filter.h)
 *   - FastLED         -> адресная лента WS2812
 *   - ESP32-audioI2S  -> аудио-движок (WiFi/SD/BT плеер)
 *   - MPU9250         -> акселерометр/гироскоп/магнитометр (I2C)
 */

#include <Arduino.h>
#include <Wire.h>

#include <U8g2lib.h>
#include <WM8978.h>
#include <EasyButton.h>
#include <FastLED.h>
#include <Audio.h>
#include <MPU9250.h>

#include "config.h"

// --- Дисплей SH1106 (программный I2C на пинах разъёма JP2: SCL=IO5, SDA=IO23) ---
U8G2_SH1106_128X64_NONAME_F_SW_I2C u8g2(U8G2_R0, /* clock=*/DISPLAY_I2C_SCL, /* data=*/DISPLAY_I2C_SDA, /* reset=*/U8X8_PIN_NONE);

// --- Аудиокодек WM8978 (адрес по I2C: 0x1A) ---
WM8978 dac;

// --- Кнопки корпуса (активный низкий, внутренние pull-up) ---
EasyButton btnLeft(BUTTON1);
EasyButton btnRight(BUTTON2);
EasyButton btnSelect(BUTTON3);

// --- Адресная лента WS2812 (NUM_LEDS на LED_PIN) ---
CRGB leds[NUM_LEDS];

// --- Аудио-движок ESP32-audioI2S ---
Audio audio;

// --- Акселерометр/гироскоп MPU-9250 (адрес по I2C: 0x68) ---
MPU9250 imu;

// ============================================================================
// Отладка через Serial (до поступления ESP-PROG)
// ============================================================================
#define DBG(...) Serial.printf(__VA_ARGS__)

// Известные адреса устройств на шине I2C (см. README.md)
struct I2cDevice {
    uint8_t addr;
    const char* name;
};
static const I2cDevice kKnownDevices[] = {
    {0x0C, "AK8963 (магнитометр)"},
    {0x1A, "WM8978 (аудиокодек)"},
    {0x3C, "SH1106 (OLED 128x64)"},
    {0x68, "MPU-9250 (акселерометр+гироскоп)"},
    {0x69, "MPU-9250 (акселерометр+гироскоп, alt)"},
};

// Ищет имя известного устройства по адресу; для неизвестных возвращает nullptr.
static const char* deviceNameByAddr(uint8_t addr) {
    for (const auto& d : kKnownDevices) {
        if (d.addr == addr) {
            return d.name;
        }
    }
    return nullptr;
}

// ----------------------------------------------------------------------------
// Проверка шины I2C: сканирование адресов 1..127, результат - в окно отладки.
// Возвращает число найденных устройств.
// ----------------------------------------------------------------------------
static int i2cScan(TwoWire& bus, int sda, int scl, const char* label) {
    DBG("[I2C] %s: scanning bus SDA=%d SCL=%d ...\r\n", label, sda, scl);

    int found = 0;
    for (uint8_t addr = 1; addr < 127; addr++) {
        bus.beginTransmission(addr);
        uint8_t err = bus.endTransmission();
        if (err == 0) {
            const char* name = deviceNameByAddr(addr);
            if (name) {
                DBG("[I2C] 0x%02X  OK  -> %s\r\n", addr, name);
            } else {
                DBG("[I2C] 0x%02X  OK  -> (неизвестное устройство)\r\n", addr);
            }
            found++;
        }
    }
    DBG("[I2C] %s: scan done, devices found: %d\r\n", label, found);
    return found;
}

// ----------------------------------------------------------------------------
// Проверка ожидаемых устройств по итогам сканирования.
// ----------------------------------------------------------------------------
static void reportExpected() {
    // Внутренняя шина (SDA=19, SCL=18): WM8978 + MPU-9250
    Wire.beginTransmission(0x1A);
    bool codecOk = (Wire.endTransmission() == 0);

    // MPU-9250 на плате T-Audio v1.6 отвечает по альтернативному адресу 0x69
    Wire.beginTransmission(0x69);
    bool imuOk = (Wire.endTransmission() == 0);
    uint8_t imuAddr = 0x69;
    if (!imuOk) {
        Wire.beginTransmission(0x68);
        imuOk = (Wire.endTransmission() == 0);
        imuAddr = 0x68;
    }

    Wire.beginTransmission(0x0C);
    bool magOk = (Wire.endTransmission() == 0);

    // Шина дисплея (JP2, SDA=23, SCL=5)
    Wire1.beginTransmission(0x3C);
    bool displayOk = (Wire1.endTransmission() == 0);

    DBG("[CHK] WM8978   (0x1A) аудиокодек [bus0 19/18]: %s\r\n", codecOk ? "RESPONDING" : "NO RESPONSE");
    DBG("[CHK] MPU-9250 (0x%02X) акселерометр+гироскоп [bus0 19/18]: %s\r\n", imuAddr, imuOk ? "RESPONDING" : "NO RESPONSE");
    DBG("[CHK] AK8963   (0x0C) магнитометр [bus0 19/18]: %s\r\n", magOk ? "RESPONDING" : "NO RESPONSE");
    DBG("[CHK] SH1106   (0x3C) дисплей [bus1 23/5]: %s\r\n", displayOk ? "RESPONDING" : "NO RESPONSE");
}

void setup() {
    Serial.begin(115200);
    delay(300);
    DBG("\r\n=== TTGO T-Audio: Stage 0 - dual I2C bus check ===\r\n");
    DBG("[SYS] Chip: %s, Rev: %d, Free heap: %lu bytes\r\n",
        ESP.getChipModel(), ESP.getChipRevision(), (unsigned long)ESP.getFreeHeap());

    // Шина 0 (внутренняя, SDA=19, SCL=18): WM8978 + MPU-9250
    Wire.begin(I2C_SDA, I2C_SCL);
    i2cScan(Wire, I2C_SDA, I2C_SCL, "bus0 codec/IMU");

    // Шина 1 (разъём JP2, SDA=23, SCL=5): дисплей SH1106
    bool displayBusOk = Wire1.begin(DISPLAY_I2C_SDA, DISPLAY_I2C_SCL);
    if (!displayBusOk) {
        DBG("[I2C] ERROR: failed to start bus1 (Wire1 SDA=%d SCL=%d)\r\n",
            DISPLAY_I2C_SDA, DISPLAY_I2C_SCL);
    } else {
        i2cScan(Wire1, DISPLAY_I2C_SDA, DISPLAY_I2C_SCL, "bus1 display/JP2");
    }

    reportExpected();

    // Если дисплей отозвался на шине 1 - снимаем аппаратный Wire1 с пинов
    // и выводим тестовую надпись через программный I2C (u8g2 SW I2C).
    if (displayBusOk) {
        Wire1.beginTransmission(0x3C);
        if (Wire1.endTransmission() == 0) {
            Wire1.end(); // освобождаем пины 23/5 перед bit-banging
            u8g2.begin();
            u8g2.firstPage();
            do {
                u8g2.setFont(u8g2_font_6x10_tf);
                u8g2.drawStr(0, 12, "TTGO T-Audio");
                u8g2.drawStr(0, 28, "I2C bus1: SDA=23 SCL=5");
                u8g2.drawStr(0, 44, "SH1106 128x64 OK");
            } while (u8g2.nextPage());
            DBG("[DISP] SH1106 test pattern drawn (SW I2C 23/5)\r\n");
        }
    }

    DBG("[SYS] Setup done.\r\n");
}

void loop() {
    // Пустой цикл: на этом шаге проверяется только сборка и шина I2C.
    delay(1000);
}
