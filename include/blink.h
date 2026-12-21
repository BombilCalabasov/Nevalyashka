/*
 * Общесистемная задача-мигалка (Task_Blink).
 *
 * Единый таймер для всех «мигающих» индикаторов: индикаторный светодиод,
 * иконки и надписи на дисплее и т.п. Задача создаётся один раз в begin()
 * и работает постоянно; подписчики регистрируются/снимаются по мере
 * необходимости (subscribe()/unsubscribe()).
 *
 * Колбэк вызывается из контекста Task_Blink с чередующейся фазой
 * (true, false, true, ...) с периодом halfPeriodMs между переключениями.
 * Внутри колбэка нельзя блокироваться; для дисплея использовать только
 * display::set*() (очередь заданий FreeRTOS).
 *
 * При subscribe() колбэк сразу вызывается с начальной фазой true.
 */
#pragma once

#include <Arduino.h>
#include <freertos/FreeRTOS.h>

namespace blink {

// Максимальное число одновременных подписчиков (слоты 0..MAX-1).
constexpr uint8_t MAX_SUBSCRIBERS = 4;

// Зарезервированные слоты подписчиков.
constexpr uint8_t ID_LED = 0;  // индикаторный светодиод (признак работы RTOS)
constexpr uint8_t ID_SD = 1;   // мигание иконки SD-карты при ошибке

// Колбэк фазы: phase - новая фаза (true/false), ctx - контекст подписчика.
// Вызывается из контекста Task_Blink - не блокироваться.
using Callback = void (*)(bool phase, void* ctx);

// Создаёт задачу Task_Blink. Вызывать один раз из setup().
bool begin();

// Подписка на мигание: id - слот 0..MAX_SUBSCRIBERS-1, halfPeriodMs -
// интервал между переключениями фазы (мс), cb - колбэк (сразу вызывается
// с начальной фазой true). Повторная подписка на занятый id заменяет запись.
bool subscribe(uint8_t id, uint32_t halfPeriodMs, Callback cb, void* ctx = nullptr);

// Отписка: колбэк больше не вызывается.
void unsubscribe(uint8_t id);

// Приостановка/возобновление генерации фаз (подписки сохраняются).
void stop();
void start();

// Минимальный остаток стека Task_Blink (слова) - для отладочного вывода.
UBaseType_t stackHighWaterMark();

}  // namespace blink