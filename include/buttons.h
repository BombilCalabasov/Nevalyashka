/*
 * Обработка кнопок корпуса (BUTTON1..BUTTON3) в задаче Task_Buttons на EasyButton.
 *
 * Кнопки опрашиваются независимо (опрос каждые 5 мс), поэтому одновременное
 * нажатие двух кнопок обрабатывается корректно: у каждой свой контекст.
 *
 * Одиночное нажатие кнопки передаётся зарегистрированному обработчику
 * (buttons::setClickHandler), удержание (>= BUTTON_HOLD_MS) - обработчику
 * buttons::setHoldHandler. Оба вызываются из контекста Task_Buttons.
 * После удержания одиночное нажатие при отпускании не генерируется
 * (так работает EasyButton: _was_btn_held).
 */
#pragma once

#include <Arduino.h>
#include <freertos/FreeRTOS.h>

namespace buttons {

// Порог удержания кнопки, мс
constexpr uint32_t HOLD_MS = 800;

// Обработчик одиночного нажатия кнопки: index 0..2 = BTN1..BTN3.
// Вызывается из контекста Task_Buttons - не блокироваться.
using ClickHandler = void (*)(uint8_t index, void* ctx);

// Обработчик удержания кнопки: index 0..2 = BTN1..BTN3.
// Вызывается из контекста Task_Buttons - не блокироваться.
using HoldHandler = void (*)(uint8_t index, void* ctx);

// Создаёт задачу Task_Buttons. Вызывать один раз из setup().
bool begin();

// Регистрация обработчика нажатий (один на все кнопки; nullptr - снять).
void setClickHandler(ClickHandler handler, void* ctx = nullptr);

// Регистрация обработчика удержаний (один на все кнопки; nullptr - снять).
void setHoldHandler(HoldHandler handler, void* ctx = nullptr);

// Минимальный остаток стека Task_Buttons (слова) - для отладочного вывода.
UBaseType_t stackHighWaterMark();

}  // namespace buttons
