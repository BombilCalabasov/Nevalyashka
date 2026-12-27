/*
 * Task_Power - мониторинг состояния электропитания (см. power_monitor.h).
 *
 * Один цикл (каждые power_monitor::PERIOD_MS):
 *   1. измерение напряжения батареи на IO35: ADC_SAMPLES замеров
 *      analogReadMilliVolts() с паузой между замерами, усечённое среднее
 *      (отбрасываются самые малое и самое большое значение), результат
 *      умножается на 2 - коэффициент делителя R41/R42 = 100k/100k, затем
 *      калибровка по коэффициенту АЦП (см. kCalibGain/kCalibOffsetMv) и
 *      экспоненциальное сглаживание;
 *   2. чтение логического уровня IO32 (внешнее питание);
 *   3. уведомление подписчика, если напряжение ушло за пределы мёртвой зоны.
 *
 * Логика порогов/гистерезиса/событий питания намеренно не реализована
 * (шаг №1 укрупнённого плана, docs/SSDP.md).
 */

#include "power_monitor.h"
#include "config.h"

#include <freertos/task.h>

namespace power_monitor {
namespace {

constexpr uint32_t kTaskStack = 4096;    // стек задачи (байты: ESP-IDF
                                         // StackType_t = uint8_t)
constexpr UBaseType_t kTaskPrio = 1;     // ниже Task_Display / Task_Buttons (2)
// Служебная задача: вместе с дисплеем, кнопками и blink на ядре CORE_SERVICE
// (ядро CORE_AUDIO оставлено под аудио-тракт).
constexpr BaseType_t kTaskCore = CORE_SERVICE;

// Пауза между замерами АЦП, мкс (задание part II, docs/SSDP.md: 50-100 мкс).
constexpr uint16_t kAdcGapUs = 75;

// Отбрасывать по этому числу самых малых и самых больших значений за цикл
// (усечённое среднее из ADC_SAMPLES замеров).
constexpr uint8_t kAdcTrim = 1;

// Калибровка АЦП: V_corr = V_raw * kCalibGainNum / kCalibGainDen - kCalibOffsetMv.
// Коэффициенты получены линейной регрессией по таблице измерений
// docs/SSDP.md (Todo for 27/12/2026, part II): эталон мультиметра на VBAT vs
// показания OLED, 6 точек 3.2..4.2 В. Остатки регрессии +/-3 мВ.
constexpr uint32_t kCalibGainNum = 99027;   // 0.99027
constexpr uint32_t kCalibGainDen = 100000;
constexpr int32_t kCalibOffsetMv = 21;      // 0.02113 В (округлено)

// Мёртвая зона уведомления, мВ: меньшие изменения считаются шумом квантования
// АЦП и не провоцируют перерисовку интерфейса.
constexpr uint32_t kNotifyDeadbandMv = 5;

TaskHandle_t s_task = nullptr;

// Показания пишутся только из Task_Power, читаются из других задач.
// volatile + атомарность 32-битных accesses ESP32: спинлок здесь не нужен,
// а portENTER_CRITICAL() в SMP-порте ESP-IDF - это только spinlock (без
// отключения прерываний), что даёт priority inversion при чтении показаний
// из задачи с более высоким приоритетом (Task_Display).
volatile uint32_t s_batteryMv = 0;
volatile bool s_usbPresent = false;
volatile bool s_valid = false;
volatile uint32_t s_notifiedMv = 0;
volatile bool s_notifiedValid = false;

// Состояние экспоненциального сглаживающего фильтра (только Task_Power):
// V_filtered = V_filtered * 0.9 + V_new * 0.1 (задание part II).
// Хранится с плавающей точкой для точности малых приращений.
float s_filteredMv = 0.0f;
bool s_filterInit = false;

UpdateCallback s_updateCb = nullptr;
void* s_updateCtx = nullptr;

// Напряжение батареи в мВ: ADC_SAMPLES замеров с паузой, усечённое среднее,
// делитель 100k/100k (x2), калибровка АЦП.
uint32_t readBatteryMv() {
    uint16_t samples[ADC_SAMPLES];
    uint8_t count = 0;
    for (uint8_t i = 0; i < ADC_SAMPLES; i++) {
        const int32_t mv = analogReadMilliVolts(BAT_CHK_PIN);
        if (mv >= 0) {
            samples[count++] = (uint16_t)mv;
        }
        delayMicroseconds(kAdcGapUs);
    }
    if (count == 0) {
        return 0;
    }

    // Сортировка вставками (32 элемента - дёшево) для усечённого среднего.
    for (uint8_t i = 1; i < count; i++) {
        const uint16_t v = samples[i];
        int8_t j = (int8_t)i - 1;
        while (j >= 0 && samples[j] > v) {
            samples[j + 1] = samples[j];
            j--;
        }
        samples[j + 1] = v;
    }

    // Усечённое среднее: отбрасываем kAdcTrim самых малых и самых больших.
    uint8_t lo = kAdcTrim;
    uint8_t hi = count - kAdcTrim;
    if (hi <= lo) {  // страховка для малого числа замеров
        lo = 0;
        hi = count;
    }
    uint32_t sum = 0;
    for (uint8_t i = lo; i < hi; i++) {
        sum += samples[i];
    }
    const uint32_t avg = sum / (hi - lo);

    // Делитель 100k/100k: на IO35 приходит половина напряжения батареи.
    uint32_t mv = avg * 2;

    // Калибровка АЦП: V_corr = V_raw * 0.99027 - 0.02113 В (в мВ).
    // Целочисленно: (mv * 99027 - 21130) / 100000.
    // Проверка на переполнение/отрицание: mv должен быть больше offset.
    if (mv * kCalibGainDen > kCalibOffsetMv * 1000) {
        mv = (mv * kCalibGainNum - kCalibOffsetMv * 1000) / kCalibGainDen;
    } else {
        mv = 0;
    }
    return mv;
}

// Один цикл опроса: измерение + сглаживание + уведомление подписчика.
void sample() {
    uint32_t mv = readBatteryMv();

    // Экспоненциальное сглаживание: V_filtered = V_filtered * 0.9 + V_new * 0.1
    if (!s_filterInit) {
        s_filteredMv = (float)mv;
        s_filterInit = true;
    } else {
        s_filteredMv = s_filteredMv * 0.9f + (float)mv * 0.1f;
    }
    mv = (uint32_t)(s_filteredMv + 0.5f);

    const bool usb = (digitalRead(USB_DETECT_PIN) == HIGH);

    bool notify = false;
    s_batteryMv = mv;
    s_usbPresent = usb;
    s_valid = true;
    if (!s_notifiedValid ||
        mv > s_notifiedMv + kNotifyDeadbandMv ||
        mv + kNotifyDeadbandMv < s_notifiedMv) {
        s_notifiedMv = mv;
        s_notifiedValid = true;
        notify = true;
    }

    if (notify && s_updateCb != nullptr) {
        s_updateCb(mv, usb, s_updateCtx);
    }

    DBG("[PWR] BAT=%u mV  USB=%s\r\n",
        (unsigned)mv, usb ? "yes" : "no");
}

void taskPower(void* param) {
    (void)param;
    TickType_t lastWake = xTaskGetTickCount();
    for (;;) {
        sample();
        vTaskDelayUntil(&lastWake, pdMS_TO_TICKS(PERIOD_MS));
    }
}

}  // namespace

bool begin() {
    if (s_task != nullptr) {
        return true;
    }

    // АЦП: 12 бит, ослабление 11 дБ (полоса до ~3.1 В на входе - с запасом для
    // половины напряжения Li-Ion 4.2 В). Фабричная калибровка подтягивается
    // самой библиотекой при первом analogReadMilliVolts().
    analogReadResolution(12);
    analogSetPinAttenuation(BAT_CHK_PIN, ADC_11db);

    // IO32: доработка платы не выполнена, пин "висит" - внутренний pull-down
    // задаёт детерминированное состояние "внешнее питание отсутствует".
    pinMode(USB_DETECT_PIN, INPUT_PULLDOWN);

    if (xTaskCreatePinnedToCore(taskPower, "Power", kTaskStack, nullptr,
                                kTaskPrio, &s_task, kTaskCore) != pdPASS) {
        s_task = nullptr;
        return false;
    }
    return true;
}

uint32_t batteryMv() {
    return s_batteryMv;
}

bool usbPresent() {
    return s_usbPresent;
}

bool valid() {
    return s_valid;
}

void setUpdateCallback(UpdateCallback cb, void* ctx) {
    s_updateCb = cb;
    s_updateCtx = ctx;
}

UBaseType_t stackHighWaterMark() {
    if (s_task == nullptr) {
        return 0;
    }
    return uxTaskGetStackHighWaterMark(s_task);
}

}  // namespace power_monitor
