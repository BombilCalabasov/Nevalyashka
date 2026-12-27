Ниже готовая сводка (ToDo) для проектирования и отладки прошивки ESP32-WROVER-B на плате TTGO TAudio v1.6 с аккумулятором 2500 мАч.

# Алгоритм работы питания платы TTGO TAudio v1.6
На плате установлен контроллер заряда/питания IP5306 (U26), который берет на себя полное обесточивание всей схемы без необходимости доработки пайкой:
* **Включение:** Короткое нажатие на штатную кнопку **RESET** (она же KEY для IP5306) запускает преобразователь +5V, от которого через DC-DC SY8089 запитывается ESP32 и периферия. При подаче питания на VIN, контроллер автоматически переходит в режим зарядки батареи, и нажатия кнопки RESET не воспринимает.
* **Принудительное выключение:** Двойное быстрое нажатие на RESET мгновенно отключает выход +5V у IP5306 (полностью обесточивает всю плату). 
_Важно: срабатывает это только при питании от батареи! См. пункт выше._
* **Автовыключение (Auto Power Off):** Если общее потребление по линии +5V падает ниже 45–50 мА и держится так 32 секунды, IP5306 сам отключает питание и уходит в сон (остаточное потребление от батареи составит всего ~50–100 мкА, чего хватит на годы хранения).

## Определение внешнего питания
Схема доработки для подключения **IO32**:
* От выхода 3.3 В регулятора U8 ME6211 через защитный резистор 1–2.2 кОм на контакт 18 (**IO32**) + стягивающий резистор 10–20 кОм с контакта 18 (IO32) на контакт 21 (GND) (поправка - на входе IO32 можно подключить внутренний pulldown резистор, поэтому дополнительный сажать на землю не надо.).
Регулятор ME6211 выдает на контакте 5 напраяжение 3,3В только при подаче питания на шину VBUS от разъёма USB. Это напряжение использовано только для питания UART, в обеспечении питанием всей схемы устройства оно не участвует. Это дает 100% вероятность определения факта подачи внешнего питания по появлению высокого уровня на **IO32**.

## Определение уровня заряда батареи
На схеме устройства вывод **IO35** жестко распаян через делитель R41/R42 (100K/100K) непосредственно к контакту "+" на разъёме подключения батареи. Это даёт возможность напрямую считывать уровень напряжения, выдаваемого в текущий момент батареей челез АЦП микроконтроллера.

В поле заголовка окна предусмотрена отдельная иконка индикации состояния батареи. Для стандартной LiIon плоской батареи 2500 мАч (типоразмер 104050) примерные пороговые значения измеряемого напряжения батареи составят:
| Уровень заряда	| Пороговое значение	|
|---------------------|----------------------------|
| 100%|4.18 – 4.20 В (полный заряд на холостом ходу / сразу после снятия с зарядки)|
|75%|~3.92 – 3.95 В|
|50% | ~3.78 – 3.80 В (длинное «плато» разряда Li-Ion) |
| 25% | ~3.65 – 3.68 В |
| 15% (порог BATTERY_LOW) |~3.52 – 3.55 В|
| 0% (CRITICAL_SHUTDOWN) | ~3.18 – 3.20 В|

# Архитектура логики питания (State Machine)

| Параметр / Поведение	| Режим POWER_USB (внешнее питание) |	Режим POWER_BATTERY (от АКБ)|
|---------------------|----------------------------|----------------------------|
| Лента WS2812B по умолчанию | **Включена** (если пользователь не выключил вручную) | **Выключена** (можно включить принудительно кнопкой)| 
| Таймер гашения экрана	| **Длинный** - 3–5 мин (или не гасить)	| **Короткий** (например, 15–30 сек бездействия)|
| Таймер простоя/паузы* |Переход в SOFT_STANDBY после гашения экрана (гасятся лента, OLED, кодек WM8978 и акселерометр MPU9250)| Переход в DEEP_SLEEP (через 32 сек чип IP5306 полностью обесточит плату)| 
| Реакция на смену кабеля| При подключении USB контроллер питания, если он был выключен, запустит всю схему; если же он работал, то ничего не поменяется. По появлению высокого уровня на **IO32** - остановить все таймеры сна. |	При отключении USB, т.е. при пропадании высокого уровня **IO32** — принудительное гашение ленты (если не было ручного запрета) и запуск таймеров АКБ |
| Индикация на OLED | Значок "вилка"**| Значок батареи с индикацией уровня заряда|

\* Таймер _Pause_ должен срабатывать в режимах _Internet Radio_ и _SDcard Player_, где подобный режим воспроизведения реализован. В режиме _Bluetooth Speaker_ необходимо определять факт передачи звука, либо следить за режимом _Mute_; если звука нет, начитать считать время простоя.

\*\* Комбинацией наличия высокого уровня на **IO32** и уровня заряда батареи на **IO35** можно разделить индикацию: мигающий значок вилки означает, что идёт заряд, т.е. напряжение на батарее ниже 4,1В; статичный значок вилки - напряжение выше 4,1В, т.е. батарея почти полностью заряжена. 

\*\*\* Выход из SOFT_STANDBY происходит по нажатию любой пользовательской кнопки ([*], [<] или [>]) или (для дальнейшей реализации) по срабатыванию акселерометра, когда устройство берут в руку.

## Обработка ситуации "Сильный разряд батареи"
Если по измерению заряда батареи на **IO35** уровень оказывается меньше 15% (~3.52–3.55 В), то устройство переходит в режим BATTERY_LOW. Для этого режима предусматривается два варианта сценария _Консервативный_ и _Умеренный_. 
| Подсистема | Консервативный сценарий | Умеренный сценарий | Подлючение USB |
|-----------|------------------|------------------------|------------------------|
| Дисплей OLED | Индикация сообщения "Батарея разряжена!" на основном поле и мигающий значок пустой батареи на панели уведомлений| Сообщение можно убрать с экрана нажатием кнопки [\*], значок батареи продолжает мигать | Индикация процесса зарядки - значок "вилка" |
| Светодиодная лента | Принудительно гасятся все светодиоды, игнорируя другие настройки | Так же| Включение, если не была до этого предварительно выключена |
| _Internet Radio_ | Встаёт на паузу, выключает Wi-Fi | Продолжает воспроизведение | Проверка WiFi, по возможности, продолжение воспроизведения трансляции выбранной радиостанции | 
| _SDcard Player_ | Встаёт на паузу | Продолжает воспроизведение | Продолжение воспроизведения, если был на паузе |
| _Bluetooth Speaker_ | Встаёт на паузу, выключает Bluetiooth | Продолжает воспроизведение | Подача напряжения на Bluetooth, возобновление подключения в последнему устройству |
|_Baby Sitter_| Транслирует в потоковом аудио звуковые импульсы большой скважности (0,5 с/5 с)| Так же | Прекращает трансляцию звуковых импульсов |

Переключение между сценариями можно реализовать в общих настройках устройства, вызываемых по кнопке [>-] из меню выбора режима работы устройства. На начальном этапе можно ограничится реализацией только умеренного сценария.

### Аварийное отключение питания при критическом разряде батареи
**Critical Shutdown** (Напряжение VBAT < 3.15–3.20 V / 0–3%): 
* при достижении этого напряжения устройство, независимо от выбранного сценария, должно показать заставку с мигающей надписью "Батарея разряжена!" на 5 секунд и принудительно уйти в DEEP_SLEEP, чтобы не доводить литиевый аккумулятор до глубокой деградации и аварийной отсечки платы защиты BMS.
* При попытке включения, если измерение батареи показывает критический уровень, устройство так же кратковременно показывает заставку "Батарея разряжена!" на 2 секунды и уходит DEEP_SLEEP; никаких других режимов не запускается.

### Гистерезис и усреднение при чтении АЦП (IO35):
При включении Wi-Fi или пиках громкости звука напряжение на аккумуляторе проседает на 0.1–0.2 В, а во время зарядки от USB — завышается на ~0.1–0.15 В.
* Необходимо фильтровать показания IO35 скользящим средним (например, по 16–32 замерам) и добавить гистерезис (например, переход в BATTERY_LOW при 14%, а выход обратно только выше 16%), иначе при просадке на басах устройство будет «дёргаться» между режимами.
* Учесть калибровку АЦП ESP32: встроенный АЦП нелинеен, поэтому в коде лучше использовать _analogReadMilliVolts(35) * 2_ (коэффициент 2 из-за делителя 100к / 100к).


# Режим DEPP_SLEEP и энергонезависимая память
Выход из DEEP_SLEEP возможен только путём нажатия кнопки RESET, и это полный холодный рестарт с очисткой всей оперативной памяти (SRAM и PSRAM).
Даже встроенная в ESP32 память RTC_DATA_ATTR здесь не поможет, потому что через 32 секунды чип IP5306 обесточит весь модуль. Поэтому единственное надежное место для хранения данных — встроенная Flash-память.

## Как правильно организовать хранение настроек во Flash (библиотека Preferences / NVS)

В экосистеме ESP32 (и в Arduino, и в ESP-IDF) для этого используется раздел NVS (Non-Volatile Storage) — через стандартную библиотеку _Preferences.h_. Она уже умеет распределять перезаписи по ячейкам Flash (Wear Leveling), чтобы память не изнашивалась.
1. Что сохраняется автоматически системными библиотеками ESP32:
	* Учетные данные Wi-Fi (SSID и пароль): Системный стек WiFi.h по умолчанию сам сохраняет последний успешный SSID и пароль в NVS, если не вызывать WiFi.disconnect(true) с параметром true (передача true стирает сохраненный пароль! В вашем коде перед сном лучше вызывать просто WiFi.disconnect(false); WiFi.mode(WIFI_OFF);).
	* Спаренные устройства Bluetooth (Bonding keys): Стек Bluetooth (Bluedroid или NimBLE) при включенном NVS также сам хранит ключи сопряжения во Flash.
2. Что нужно сохранять вручную через Preferences (перед сном или при изменении):
	* Текущий активный режим (Internet Radio / Baby Sitter и т.д.), номер выбранной станции, уровень громкости, состояние пользовательских флагов (битовую маску настроек).
	* **Важное правило для защиты Flash от износа:** Не пишите во Flash при каждом повороте энкодера или нажатии кнопки. Сохраняйте структуру настроек один раз перед уходом в DEEP_SLEEP (внутри executeDeepSleep()), либо по отложенному таймеру (например, через 5 секунд после последнего изменения настройки).

## Логика работы задачи сохранения настроек в NVS (FreeRTOS)
1. Для всех настроек, которые необходимо восстанавливать после полного сброса памяти устройства, создаётся структура с наименованием, для примера, NVS_Settings. При начальном запуске устройства все элементы этой структуры объявляются равными "0", а так же поднимается флаг "ReadNVStoRAM".
2. Для обслуживания этой структуры создаётся задача RTOS с низким приоритетом выполнени и интервалом запуска 10-15 секунд. Интервал нужен для обработки случая, когда пользователь решил вернуть только что внесённую настройку.
3. В первый момент после запуска устройства задача определеяет по флагу, что в оперативной памяти данная структура пуста, и на основании этого считывает копию структуры из NVS.
4. В дальнейшем, при работе устройства, после изменения какого-либо параметра настроек, который выходит в данную структуру NVS_Settings, и в момент выхода из меню настроек поднимается флаг WriteRAMtoNVS, по которму задача запускается и после небольшой задержки сохраняет копию структуры из RAM в NVS. Флаг сбрасывается.

## Что должно входить в структуру NVS_Settings (предварительно)
* Последный выбранный рабочий режим
* Текущий рабочий режим
* Установленный уровень громкости\*
* Для интернет-радио:
   * Адрес сервера
   * Номер выбранной станции
* Состояние пользовательских флагов

\* Примечание: нулевой уровень громкости не должен сохраняться в NVS. Даже если пользователь установил уровень громкости равным "0", сохраняться должен некий минимальный уровень, чтобы после включения и выбора какого-либо режима устройство издавало звук, а не молчало.

# План задач по прошивке (ToDo)
1. Подготовка к уходу в сон (реализация функции goToSleep())

Вызывать эту функцию по таймеру бездействия пользователя:
* Гасить OLED-дисплей 1.3": Отправить команду отключения матрицы и встроенного преобразователя по I2C (u8g2.setPowerSave(1) или display.ssd1306_command(0xAE)).
* Погасить адресные светодиоды: Отправить черный цвет (0, 0, 0) на все 12 светодиодов WS2812B по IO22 (в погашенном виде они потребляют ~10 мА — это ниже порога отключения IP5306).
* Усыпить аудиочасть (если используется): Отправить команду Standby/Sleep по I2C в кодек WM8978 и перевести усилитель в режим Shutdown.
* Перевести ESP32 в Deep Sleep: Вызвать esp_deep_sleep_start(). После этого общее потребление платы упадет до ~10–15 мА, и ровно через 32 секунды чип IP5306 сам полностью обесточит устройство.

2. Защита от ложного выключения во время работы (проверить после сборки)

* Замерить ток в активном простое: Когда устройство включено (экран горит, но звук не играет и Wi-Fi спит), проверить мультиметром ток от батареи.
* Добавить «импульс удержания» (если ток окажется < 50 мА): Если в тихом режиме работы плата начнет сама выключаться каждые 32 секунды, добавить в основной цикл программный таймер (раз в 20–25 секунд), который на 50–100 мс создает кратковременную нагрузку > 50 мА (например, тускло зажигает один светодиод WS2812B или кратковременно нагружает свободный GPIO через резистор ~68–100 Ом).

3. Что НЕ требует доработки в коде и схеме

* USB-UART мост (CP2104) и его LDO (ME6211): Питаются только от VBUS (USB), при работе от батареи полностью обесточены.
* Штатный светодиод питания на +3V3 (через 2 кОм) и делитель IO35: Обесточатся автоматически при срабатывании Auto Power Off в IP5306; остаточный ток делителя (~20 мкА) для АКБ 2500 мАч некритичен.


## Пример кода

Ниже готовый, структурированный шаблон на C++ (фреймворк Arduino для PlatformIO), который реализует:
1. Таймер бездействия для автоматического ухода в сон.
2. Программное усыпление OLED-дисплея, адресных светодиодов WS2812B и аудиокодека WM8978.
3. Опциональный «импульс удержания» (Keep-Alive), чтобы контроллер питания IP5306 не отключал плату во время активной работы, если нагрузка упадет ниже 50 мА.

1. Конфигурация platformio.ini

Добавьте популярные библиотеки для экрана и светодиодов в ваш файл проекта:

```ini
[env:esp32dev]
platform = espressif32
board = esp32dev
framework = arduino
monitor_speed = 115200
board_build.partitions = huge_app.csv
build_flags = 
    -DBOARD_HAS_PSRAM
    -mfix-esp32-psram-cache-issue

lib_deps =
    olikraus/U8g2@^2.35.19
    adafruit/Adafruit NeoPixel@^1.12.2
```

2. Код PowerManager под FreeRTOS (C++ / PlatformIO)

```cpp
#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <U8g2lib.h>
#include <Adafruit_NeoPixel.h>
#include "esp_sleep.h"

// FreeRTOS headers
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "freertos/queue.h"

// --- Пины TTGO TAudio v1.6 ---
#define USB_DETECT_PIN   32   // Контакт 18 на JP2 (через делитель с VBUS или выход ME6211)
#define BAT_ADC_PIN      35   // Встроенный делитель АКБ 100к / 100к

#define SYS_I2C_SDA      19   // Шина 1 (Wire): WM8978 + MPU9250
#define SYS_I2C_SCL      18
#define OLED_I2C_SDA     23   // Шина 2 (Wire1): внешний OLED 1.3"
#define OLED_I2C_SCL     5

#define NEOPIXEL_PIN     22
#define NEOPIXEL_COUNT   12

#define WM8978_ADDR      0x1A
#define MPU9250_ADDR     0x68

// --- Тайминги (в миллисекундах) ---
const uint32_t BAT_DISPLAY_OFF_MS     = 20 * 1000;
const uint32_t BAT_DEEP_SLEEP_MS      = 60 * 1000;
const uint32_t USB_STANDBY_MS         = 5 * 60 * 1000;
const uint32_t KEEP_ALIVE_INTERVAL_MS = 20 * 1000;

// --- Пороги АКБ (мВ) ---
const uint16_t BAT_LOW_ENTER_MV       = 3520;
const uint16_t BAT_LOW_EXIT_MV        = 3550;
const uint16_t BAT_CRITICAL_SHUT_MV   = 3180;

U8G2_SH1106_128X64_NONAME_F_2ND_HW_I2C u8g2(U8G2_R0, U8X8_PIN_NONE);
Adafruit_NeoPixel strip(NEOPIXEL_COUNT, NEOPIXEL_PIN, NEO_GRB + NEO_KHZ800);

// --- Примитивы синхронизации FreeRTOS ---
SemaphoreHandle_t xSysI2CMutex  = NULL; // Защита Wire (WM8978, MPU9250)
SemaphoreHandle_t xOledI2CMutex = NULL; // Защита Wire1 (OLED)
SemaphoreHandle_t xLedMutex     = NULL; // Защита ленты WS2812B
QueueHandle_t     xPowerQueue   = NULL; // Очередь событий для менеджера питания

// --- Типы событий для очереди ---
enum PowerEventType {
    EVT_USER_ACTIVITY,    // Любое нажатие кнопки (сброс таймера сна / пробуждение)
    EVT_TOGGLE_LED,       // Команда принудительного вкл/выкл ленты
    EVT_PLAYBACK_START,   // Начало воспроизведения / работы радионяни
    EVT_PLAYBACK_STOP     // Пауза / остановка
};

struct PowerEvent {
    PowerEventType type;
};

enum PowerSource { POWER_BATTERY, POWER_USB };

// --- Вспомогательный API для вызова из других задач (UI, Audio, Buttons) ---
void sendPowerEvent(PowerEventType type, bool fromISR = false) {
    if (!xPowerQueue) return;
    PowerEvent evt = { type };
    if (fromISR) {
        BaseType_t xHigherPriorityTaskWoken = pdFALSE;
        xQueueSendFromISR(xPowerQueue, &evt, &xHigherPriorityTaskWoken);
        if (xHigherPriorityTaskWoken) portYIELD_FROM_ISR();
    } else {
        xQueueSend(xPowerQueue, &evt, pdMS_TO_TICKS(10));
    }
}

// --- Чтение калиброванного напряжения АКБ ---
uint16_t readBatteryVoltageMv() {
    uint32_t sum = 0;
    for (uint8_t i = 0; i < 16; i++) {
        sum += analogReadMilliVolts(BAT_ADC_PIN);
    }
    return (uint16_t)((sum / 16) * 2);
}

// --- Потокобезопасное управление системной периферией (Wire) ---
void setSystemPeripheralsSleep(bool sleep) {
    if (xSemaphoreTake(xSysI2CMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        auto writeWM8978 = [](uint8_t reg, uint16_t val) {
            Wire.beginTransmission(WM8978_ADDR);
            Wire.write((reg << 1) | ((val >> 8) & 0x01));
            Wire.write(val & 0xFF);
            Wire.endTransmission();
        };

        if (sleep) {
            writeWM8978(0x01, 0x000);
            writeWM8978(0x02, 0x000);
            writeWM8978(0x03, 0x000);
        }

        Wire.beginTransmission(MPU9250_ADDR);
        Wire.write(0x6B);
        Wire.write(sleep ? 0x40 : 0x01);
        Wire.endTransmission();

        xSemaphoreGive(xSysI2CMutex);
    }
}

// --- Потокобезопасное управление OLED (Wire1) ---
void setDisplayActive(bool active, bool &isDisplayOn) {
    if (isDisplayOn == active) return;
    if (xSemaphoreTake(xOledI2CMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        isDisplayOn = active;
        u8g2.setPowerSave(active ? 0 : 1);
        xSemaphoreGive(xOledI2CMutex);
    }
}

// --- Потокобезопасное управление лентой WS2812B ---
void applyLedState(bool shouldBeOn, bool &isLedActive) {
    if (shouldBeOn == isLedActive) return;
    if (xSemaphoreTake(xLedMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        isLedActive = shouldBeOn;
        if (isLedActive) {
            strip.fill(strip.Color(0, 50, 120));
        } else {
            strip.clear();
        }
        strip.show();
        xSemaphoreGive(xLedMutex);
    }
}

// --- Полный уход в Deep Sleep ---
void executeDeepSleep(bool &isDisplayOn, bool &isLedActive) {
    applyLedState(false, isLedActive);
    setDisplayActive(false, isDisplayOn);
    setSystemPeripheralsSleep(true);

    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);

    Serial.flush();
    vTaskDelay(pdMS_TO_TICKS(50));
    esp_deep_sleep_start();
}

// --- Главная задача FreeRTOS: Менеджер питания ---
void vPowerManagerTask(void *pvParameters) {
    PowerSource currentPower = (digitalRead(USB_DETECT_PIN) == HIGH) ? POWER_USB : POWER_BATTERY;
    bool isPlaying     = false;
    bool isSoftStandby = false;
    bool isDisplayOn   = true;
    bool isBatteryLow  = false;
    bool isLedActive   = false;
    int8_t ledOverride = 0; // 0 = авто, 1 = принудительно ВКЛ, -1 = принудительно ВЫКЛ

    TickType_t xLastWakeTime = xTaskGetTickCount();
    uint32_t lastActivityMs  = millis();
    uint32_t lastKeepAliveMs = millis();
    uint32_t lastBatCheckMs  = 0;

    setSystemPeripheralsSleep(false);
    setDisplayActive(true, isDisplayOn);
    applyLedState(currentPower == POWER_USB, isLedActive);

    PowerEvent evt;

    for (;;) {
        // 1. Обработка событий из очереди без блокировки
        while (xQueueReceive(xPowerQueue, &evt, 0) == pdTRUE) {
            switch (evt.type) {
                case EVT_USER_ACTIVITY:
                    lastActivityMs = millis();
                    if (isSoftStandby || !isDisplayOn) {
                        isSoftStandby = false;
                        setSystemPeripheralsSleep(false);
                        setDisplayActive(true, isDisplayOn);
                    }
                    break;

                case EVT_TOGGLE_LED:
                    lastActivityMs = millis();
                    if (isSoftStandby || !isDisplayOn) {
                        isSoftStandby = false;
                        setSystemPeripheralsSleep(false);
                        setDisplayActive(true, isDisplayOn);
                    } else {
                        ledOverride = isLedActive ? -1 : 1;
                    }
                    break;

                case EVT_PLAYBACK_START:
                    isPlaying = true;
                    lastActivityMs = millis();
                    break;

                case EVT_PLAYBACK_STOP:
                    isPlaying = false;
                    lastActivityMs = millis();
                    break;
            }
        }

        // 2. Отслеживание подключения / отключения USB
        PowerSource detectedPower = (digitalRead(USB_DETECT_PIN) == HIGH) ? POWER_USB : POWER_BATTERY;
        if (detectedPower != currentPower) {
            currentPower   = detectedPower;
            ledOverride    = 0;
            isSoftStandby  = false;
            lastActivityMs = millis();
            setSystemPeripheralsSleep(false);
            setDisplayActive(true, isDisplayOn);
        }

        // 3. Проверка заряда АКБ (раз в 2 секунды при работе от батареи)
        uint32_t now = millis();
        if (currentPower == POWER_BATTERY && (now - lastBatCheckMs >= 2000)) {
            lastBatCheckMs = now;
            uint16_t vbat = readBatteryVoltageMv();

            if (vbat > 2500 && vbat <= BAT_CRITICAL_SHUT_MV) {
                if (xSemaphoreTake(xOledI2CMutex, pdMS_TO_TICKS(200)) == pdTRUE) {
                    u8g2.setPowerSave(0);
                    u8g2.clearBuffer();
                    u8g2.setFont(u8g2_font_6x10_tf);
                    u8g2.drawStr(15, 35, "Battery Critical!");
                    u8g2.sendBuffer();
                    xSemaphoreGive(xOledI2CMutex);
                }
                vTaskDelay(pdMS_TO_TICKS(2000));
                executeDeepSleep(isDisplayOn, isLedActive);
            }

            if (!isBatteryLow && vbat <= BAT_LOW_ENTER_MV) {
                isBatteryLow = true;
            } else if (isBatteryLow && vbat >= BAT_LOW_EXIT_MV) {
                isBatteryLow = false;
            }
        }

        // 4. Актуализация состояния светодиодной ленты
        bool wantLedOn = false;
        if (isSoftStandby || (currentPower == POWER_BATTERY && isBatteryLow && ledOverride != 1)) {
            wantLedOn = false;
        } else if (ledOverride == 1) {
            wantLedOn = true;
        } else if (ledOverride == -1) {
            wantLedOn = false;
        } else {
            wantLedOn = (currentPower == POWER_USB);
        }
        applyLedState(wantLedOn, isLedActive);

        // 5. Логика таймеров бездействия
        uint32_t idleTime = now - lastActivityMs;

        if (currentPower == POWER_BATTERY) {
            if (isDisplayOn && idleTime >= BAT_DISPLAY_OFF_MS) {
                setDisplayActive(false, isDisplayOn);
            }
            if (!isPlaying && idleTime >= BAT_DEEP_SLEEP_MS) {
                executeDeepSleep(isDisplayOn, isLedActive);
            }
            if (isPlaying && !isLedActive && (now - lastKeepAliveMs >= KEEP_ALIVE_INTERVAL_MS)) {
                lastKeepAliveMs = now;
                if (xSemaphoreTake(xLedMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
                    strip.setPixelColor(0, strip.Color(150, 150, 150));
                    strip.show();
                    vTaskDelay(pdMS_TO_TICKS(60));
                    strip.setPixelColor(0, strip.Color(0, 0, 0));
                    strip.show();
                    xSemaphoreGive(xLedMutex);
                }
            }
        } else {
            if (!isPlaying && !isSoftStandby && idleTime >= USB_STANDBY_MS) {
                isSoftStandby = true;
                applyLedState(false, isLedActive);
                setDisplayActive(false, isDisplayOn);
                setSystemPeripheralsSleep(true);
            }
        }
vTaskDelayUntil(&xLastWakeTime, pdMS_TO_TICKS(100));
}
}
void setup() {
    Serial.begin(115200);
    pinMode(USB_DETECT_PIN, INPUT);
    analogReadResolution(12);
    xSysI2CMutex  = xSemaphoreCreateMutex();
    xOledI2CMutex = xSemaphoreCreateMutex();
    xLedMutex     = xSemaphoreCreateMutex();
    xPowerQueue   = xQueueCreate(10, sizeof(PowerEvent));
    Wire.begin(SYS_I2C_SDA, SYS_I2C_SCL);
    Wire1.begin(OLED_I2C_SDA, OLED_I2C_SCL);
    u8g2.begin();
    strip.begin();
    xTaskCreatePinnedToCore(
        vPowerManagerTask,
        "PowerManager",
        4096,
        NULL,
        2,
        NULL,
        1
    );
}
void loop() {
    vTaskDelete(NULL);
}
```

### Особенности архитектуры под FreeRTOS

1. Отдельная задача vPowerManagerTask: Опрашивает пин IO32, измеряет заряд батареи с фильтрацией и следит за таймерами бездействия с периодом 100 мс через неблокирующий vTaskDelayUntil.
2. Мьютексы для периферии (xSysI2CMutex, xOledI2CMutex, xLedMutex): Гарантируют, что задача питания не начнёт усыплять аудиокодек WM8978, экран или ленту в тот момент, когда другая задача (например, аудиоплеер или интерфейс) пишет в ту же шину I2C.
3. Потокобезопасные события (xPowerEventQueue): Кнопки (из своих задач или прерываний ISR) и аудиоплеер отправляют сообщения в очередь, а не меняют флаги напрямую, что исключает гонку данных (Race Conditions).
4. Программный vTaskDelay вместо delay(): Никаких блокировок ядра при импульсах удержания и индикации критического разряда.


### Как взаимодействовать с этим модулем из других задач
* **В задаче/прерывании кнопок (`IO34`, `IO36`, `IO39`):** вызывайте `sendPowerEvent(EVT_USER_ACTIVITY);` при любом нажатии и `sendPowerEvent(EVT_TOGGLE_LED);` при команде переключения подсветки.
* **В задаче аудиоплеера / радионяни:** при старте потока вызывайте `sendPowerEvent(EVT_PLAYBACK_START);`, при паузе или остановке — `sendPowerEvent(EVT_PLAYBACK_STOP);`.
* **При отрисовке интерфейса (UI Task):** перед обращением к `u8g2` обязательно берите мьютекс `xSemaphoreTake(xOledI2CMutex, portMAX_DELAY)` и проверяйте флаг `isDisplayOn`, чтобы не будить контроллер экрана случайной перерисовкой кадров.

### На что обратить внимание при интеграции
3. (устарело, игнорируем) Настройка keepPowerBankAwake(): После финальной сборки платы замерьте ток потребления от аккумулятора при включенном экране. Если он стабильно выше 55–60 мА, функцию keepPowerBankAwake() можно полностью удалить из loop(), чтобы светодиод не мигал каждые 20 секунд.