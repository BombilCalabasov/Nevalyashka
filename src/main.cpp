/*
 * TTGO T-Audio - прошивка, Этап 1 (скелет устройства).
 *
 * Назначение:
 *   1. Ядро FreeRTOS: ядро уже запущено Arduino-обвязкой ESP32, поэтому
 *      задачи создаются через xTaskCreate() прямо из setup().
 *   2. Отладка через Serial/printf (до поступления ESP-PROG) - весь код
 *      отладки обёрнут в #if DEBUG == 1 (макрос в config.h, переопределяется
 *      из platformio.ini: -DDEBUG=0).
 *   3. Проверка ДВУХ шин I2C (сканер адресов 1..127) с выводом результата
 *      в окно отладки:
 *        - внутренняя шина платы (SDA=IO19, SCL=IO18): аудиокодек WM8978
 *          (0x1A) и IMU MPU-9250 (0x69);
 *        - шина разъёма JP2 (SDA=IO23, SCL=IO5): внешний дисплей SH1106
 *          (0x3C).
 *   4. Мигание индикаторным светодиодом на IO22 (LED_PIN: одиночный
 *      светодиод на плате подключён параллельно адресной ленте) - признак
 *      нормальной работы FreeRTOS. Мигание выполняется через общесистемную
 *      задачу-мигалку blink (blink.h/.cpp).
 *   5. Подсистема дисплея (display.h/.cpp): Task_Display - единственный
 *      владелец u8g2, обновление экрана через очередь заданий FreeRTOS.
 *   6. Task_Buttons (buttons.h/.cpp): кнопки BTN1..BTN3 на EasyButton.
 *   7. SD-монитор (sd_monitor.h/.cpp): состояние SD-карты и индикация
 *      в заголовке дисплея (пока - отладочное переключение по BTN3).
 *   8. Монитор электропитания (power_monitor.h/.cpp): Task_Power - измерение
 *      напряжения батареи (IO35, АЦП) и внешнего питания (IO32).
 *
 * Библиотеки:
 *   - U8g2            -> дисплей SH1106 128x64 (I2C)        (display.cpp)
 *   - WM8978          -> аудиокодек (I2C)
 *   - EasyButton      -> 3 кнопки корпуса (локальная lib/)  (buttons.cpp)
 *   - FastLED         -> адресная лента WS2812
 *   - ESP32-audioI2S  -> аудио-движок (WiFi/SD/BT плеер)
 *   - MPU9250         -> акселерометр/гироскоп/магнитометр (I2C)
 */

#include <Arduino.h>
#include <Wire.h>
#include <esp_attr.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <WM8978.h>
#include <FastLED.h>
#include <Audio.h>
#include <MPU9250.h>

#include "config.h"
#include "display.h"
#include "buttons.h"
#include "blink.h"
#include "sd_monitor.h"
#include "power_monitor.h"
#include "main_menu.h"

// --- Аудиокодек WM8978 (адрес по I2C: 0x1A) ---
WM8978 dac;

// --- Адресная лента WS2812 (NUM_LEDS на LED_PIN) ---
CRGB leds[NUM_LEDS];

// --- Аудио-движок ESP32-audioI2S ---
Audio audio;

// --- Акселерометр/гироскоп MPU-9250 (адрес по I2C: 0x68) ---
MPU9250 imu;

// ============================================================================
// Диагностика сбросов ESP32 (без аппаратного отладчика - через RTC-память).
//
// RTC_DATA_ATTR сохраняет данные при программном сбросе (brownout, panic, WDT)
// и обнуляется только при полном обесточивании платы (отключение IP5306 /
// снятие батареи+USB). Это позволяет отличить:
//   - программный/аппаратный сброс ESP32 (RTC-счётчик жив, причина сохранена);
//   - полное обесточивание платы (RTC-счётчик обнулён - холодный старт).
//
// Причина сброса берётся из esp_reset_reason(); причина и время работы до
// сброса показываются в окне настроек, чтобы причину можно было увидеть без
// подключённого Serial (плата от батареи).
// ============================================================================
namespace {

// Переживают программный сброс (RTC-память), но не полное обесточивание.
RTC_DATA_ATTR uint32_t s_bootCount = 0;          // число загрузок с момента включения питания
RTC_DATA_ATTR int s_lastReason = -1;             // esp_reset_reason() последнего сброса
RTC_DATA_ATTR uint32_t s_lastUptimeS = 0;        // uptime текущего запуска (обновляется в loop)

// Значения текущего запуска (RAM): фиксируются в setup().
int s_bootReason = -1;        // причина текущего сброса
uint32_t s_prevUptimeS = 0;   // время работы до последнего сброса (из RTC-памяти)
uint32_t s_bootTimeMs = 0;    // millis() на старте (для расчёта uptime)

// Человекочитаемое имя причины сброса.
const char* resetReasonName(esp_reset_reason_t r) {
    switch (r) {
    case ESP_RST_POWERON:   return "POWERON";
    case ESP_RST_EXT:       return "EXT";
    case ESP_RST_SW:        return "SW";
    case ESP_RST_PANIC:     return "PANIC";
    case ESP_RST_INT_WDT:   return "INT_WDT";
    case ESP_RST_TASK_WDT:  return "TASK_WDT";
    case ESP_RST_WDT:       return "WDT";
    case ESP_RST_DEEPSLEEP: return "DEEPSLEEP";
    case ESP_RST_BROWNOUT:  return "BROWNOUT";
    case ESP_RST_SDIO:      return "SDIO";
    default:                return "UNKNOWN";
    }
}

}  // namespace

// Причина текущего сброса (для окна настроек и отладки).
const char* lastResetReasonName() {
    return resetReasonName(static_cast<esp_reset_reason_t>(s_bootReason));
}

// Время работы (с) до последнего сброса (из RTC-памяти, шаг обновления 10 с).
uint32_t lastBootUptimeS() {
    return s_prevUptimeS;
}

// Секунд работы текущего запуска до текущего момента.
uint32_t currentUptimeS() {
    return (millis() - s_bootTimeMs) / 1000;
}

// ============================================================================
// Отладка через Serial (до поступления ESP-PROG)
// Весь отладочный код - под #if DEBUG == 1 (макрос DBG - в config.h).
// ============================================================================
#if DEBUG == 1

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
// Возвращает true, если дисплей SH1106 отозвался на шине разъёма JP2.
// ----------------------------------------------------------------------------
static bool reportExpected() {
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

    return displayOk;
}

#endif // DEBUG == 1

// ============================================================================
// Задачи FreeRTOS
//
// В Arduino-сборке ESP32 ядро FreeRTOS уже запущено (loop() - это обычная
// задача). Поэтому дополнительные задачи создаются через xTaskCreate() в
// setup() и не требуют собственного vTaskStartScheduler().
// ============================================================================
#define LED_BLINK_HALF_MS 500

// Мигание индикаторным светодиодом на IO22 (LED_PIN, параллельно ленте).
// Мигание подтверждает, что планировщик FreeRTOS работает.
static void ledBlinkCb(bool phase, void* ctx) {
    (void)ctx;
    digitalWrite(STATUS_LED_PIN, phase ? HIGH : LOW);
}

void setup() {
#if DEBUG == 1
    Serial.begin(115200);
    delay(300);
    DBG("\r\n=== TTGO T-Audio: Stage 1 - FreeRTOS + display + buttons ===\r\n");
    DBG("[SYS] Chip: %s, Rev: %d, Free heap: %lu bytes\r\n",
        ESP.getChipModel(), ESP.getChipRevision(), (unsigned long)ESP.getFreeHeap());
#endif

    // --- Диагностика сбросов: причина текущего сброса и статистика ---
    // esp_reset_reason() - причина только что случившегося сброса этого запуска.
    // Блок вне #if DEBUG: окно настроек показывает причину и при DEBUG=0.
    const esp_reset_reason_t reason = esp_reset_reason();
    s_bootReason = (int)reason;
    s_prevUptimeS = s_lastUptimeS;  // время работы до сброса (обновляется в loop)
    s_bootTimeMs = millis();
    s_bootCount++;
    DBG("[RST] boot #%lu, reason=%s (%d), previous uptime=%lu s\r\n",
        (unsigned long)s_bootCount, resetReasonName(reason), (int)reason,
        (unsigned long)s_prevUptimeS);
    // Сохранить причину текущего сброса в RTC-память: если следующий запуск
    // будет программным (brownout/panic/WDT), эти данные переживут его и
    // покажут причину в окне настроек.
    s_lastReason = (int)reason;
    s_lastUptimeS = 0;

#if DEBUG == 1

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

    bool displayOk = reportExpected();

    // Пины 23/5 освобождаем в любом случае: дисплей работает через
    // программный I2C (u8g2 SW I2C) и не должен делить их с Wire1.
    if (displayBusOk) {
        Wire1.end();
    }
    if (!displayOk) {
        DBG("[DISP] WARNING: SH1106 not detected on 0x3C\r\n");
    }
#endif // DEBUG == 1

    // Подсистема дисплея: очередь заданий + Task_Display (SW I2C 23/5).
    // Вся отрисовка - только через задания очереди, в том числе из setup().
    if (!display::begin()) {
        DBG("[DISP] ERROR: failed to start display subsystem\r\n");
    }

    // Начальное содержимое окна: статусы заголовка и панель подсказок.
    // Всё - через очередь заданий Task_Display. Иконка SD управляется
    // SD-монитором (см. sd_monitor::begin()).
    display::setFlag(display::Zone::Wifi, true);
    display::setFlag(display::Zone::Bt, true);
    display::setFlag(display::Zone::Mic, true);
    display::setTime(0, 0, false);
    display::setBattery(100, true);
    display::setHint("< prev  * ok  next >");

    // Общесистемная задача-мигалка: светодиод + мигающие индикаторы дисплея.
    if (!blink::begin()) {
        DBG("[BLINK] ERROR: failed to start blink subsystem\r\n");
    }
    pinMode(STATUS_LED_PIN, OUTPUT);
    blink::subscribe(blink::ID_LED, LED_BLINK_HALF_MS, ledBlinkCb);

    // Кнопки корпуса: Task_Buttons на EasyButton
    if (!buttons::begin()) {
        DBG("[BTN] ERROR: failed to start buttons subsystem\r\n");
    }

    // SD-монитор: индикация состояния SD-карты (пока - отладочное переключение
    // через sd_monitor::cycleState(); обработчик кнопок принадлежит главному меню).
    if (!sd_monitor::begin()) {
        DBG("[SD] ERROR: failed to start SD monitor\r\n");
    }

    // Монитор электропитания: Task_Power (IO35 - АЦП батареи, IO32 - внешнее
    // питание), период 500 мс, низкий приоритет. Пока только измерение
    // (шаг №1 укрупнённого плана, docs/SSDP.md).
    if (!power_monitor::begin()) {
        DBG("[PWR] ERROR: failed to start power monitor\r\n");
    }

    // Главное меню выбора режима работы: рендерер основной зоны дисплея
    // (иконка + подпись + стрелки) и обработчики кнопок.
    if (!main_menu::begin()) {
        DBG("[MENU] ERROR: failed to start main menu\r\n");
    }

    DBG("[SYS] Setup done.\r\n");
}

void loop() {
    // Ядро FreeRTOS уже работает (loop() - обычная задача Arduino).
    // Всю работу выполняют созданные задачи; loop() периодически печатает
    // диагностику (под DEBUG) и спит.
#if DEBUG == 1
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(10000));
        // Время работы до сброса: обновляем RTC-память каждые 10 с, чтобы при
        // следующем программном сбросе была видна длительность работы.
        s_lastUptimeS = currentUptimeS();
        DBG("[RTOS] stack HWM words: display=%u buttons=%u blink=%u power=%u, display dropped jobs=%lu\r\n",
            (unsigned)display::stackHighWaterMark(),
            (unsigned)buttons::stackHighWaterMark(),
            (unsigned)blink::stackHighWaterMark(),
            (unsigned)power_monitor::stackHighWaterMark(),
            (unsigned long)display::droppedJobs());
        // Сырые уровни кнопок: GPIO34/36/39 - input-only, внутреннего pull-up нет
        DBG("[PIN] IO%d=%d IO%d=%d IO%d=%d (1 = отпущена, 0 = нажата)\r\n",
            BUTTON1, digitalRead(BUTTON1),
            BUTTON2, digitalRead(BUTTON2),
            BUTTON3, digitalRead(BUTTON3));
    }
#else
    vTaskDelay(portMAX_DELAY);
#endif
}
