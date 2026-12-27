/*
 * Монитор системы электропитания (Task_Power).
 *
 * Периодически (PERIOD_MS) опрашивает состояние питания платы TTGO T-Audio
 * v1.6 (см. docs/PowerSystem_summary.md):
 *   - IO35 (BAT_CHK_PIN) - напряжение батареи через делитель R41/R42
 *     100k/100k (встроенный АЦП, канал ADC1_CH7 - с Wi-Fi не конфликтует);
 *   - IO32 (USB_DETECT_PIN) - факт подачи внешнего питания (выход LDO
 *     ME6211 от шины VBUS).
 *
 * Задача создаётся один раз в begin() и работает постоянно: низкий приоритет
 * (ниже Task_Display и Task_Buttons) и то же ядро, что и у них.
 *
 * Текущий этап (шаг №1 укрупнённого плана, docs/SSDP.md): реализовано только
 * ИЗМЕРЕНИЕ и отдача показаний. Пороги BATTERY_LOW / CRITICAL_SHUTDOWN,
 * гистерезис, таймеры сна и события питания - НЕ реализованы.
 *
 * Внимание: доработка платы под IO32 ещё не выполнена, пин "висит". Для
 * детерминированности включён внутренний pull-down: до пайки IO32 читается
 * как LOW ("внешнее питание отсутствует").
 */
#pragma once

#include <Arduino.h>
#include <freertos/FreeRTOS.h>

namespace power_monitor {

// Период опроса состояния питания, мс
constexpr uint32_t PERIOD_MS = 500;

// Число замеров АЦП за один опрос (усечённое среднее с отбрасыванием
// min/max; см. docs/SSDP.md, Todo for 27/12/2026 part II: 32 отсчёта)
constexpr uint8_t ADC_SAMPLES = 32;

// Колбэк обновления показаний. Вызывается из контекста Task_Power при
// изменении напряжения за пределами мёртвой зоны. Не блокироваться; для
// дисплея использовать только display::*() (очередь заданий FreeRTOS).
//   mv  - напряжение батареи в мВ (уже с учётом делителя 100k/100k);
//   usb - высокий уровень на IO32 (внешнее питание).
using UpdateCallback = void (*)(uint32_t mv, bool usb, void* ctx);

// Создаёт задачу Task_Power. Вызывать один раз из setup().
bool begin();

// Последние измеренные значения (потокобезопасное чтение).
uint32_t batteryMv();   // напряжение батареи, мВ
bool usbPresent();      // уровень IO32: true - внешнее питание
bool valid();           // показания хотя бы раз измерены

// Регистрация колбэка обновления показаний (nullptr - снять).
void setUpdateCallback(UpdateCallback cb, void* ctx = nullptr);

// Минимальный остаток стека Task_Power (слова) - для отладочного вывода.
UBaseType_t stackHighWaterMark();

}  // namespace power_monitor
