/*
 * Подсистема дисплея TTGO T-Audio (см. docs/display_subsystem.txt).
 *
 * - Единственный владелец u8g2 (SH1106 128x64, программный I2C SDA=23/SCL=5) -
 *   задача Task_Display. Все остальные задачи и setup() работают с экраном
 *   только через очередь заданий FreeRTOS (функции display::*).
 * - Разметка: панель заголовка 128x16 (инверсная) + информационное окно
 *   128x48; в нижней части окна - панель подсказок 128x8.
 * - Заголовок разбит на фиксированные зоны: WiFi, BT, SD, Mic (слева,
 *   16x16 каждая), Time (иконка часов + "HH:MM") и Batt (справа).
 *   Обновление зоны перерисовывает только её (updateDisplayArea), полное
 *   обновление экрана - sendBuffer.
 * - Оверлеи (диалоги поверх окна): pushOverlay() сохраняет буфер и состояние
 *   окна и рисует поверх; popOverlay() восстанавливает сохранённое.
 */
#pragma once

#include <Arduino.h>
#include <U8g2lib.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

namespace display {

constexpr uint8_t WIDTH = 128;
constexpr uint8_t HEIGHT = 64;
constexpr uint8_t HEADER_H = 16;               // панель заголовка окна
constexpr uint8_t HINT_H = 8;                  // панель подсказок
constexpr uint8_t HINT_Y = HEIGHT - HINT_H;    // 56
constexpr uint8_t INFO_LINES = 4;              // строки инфо-окна (шрифт 6x10)
constexpr uint8_t TEXT_MAX = 21;               // 21 символ 6x10 = 126 px
constexpr uint8_t LABELS = 3;                  // зоны меток BTN1..BTN3
constexpr uint8_t LABEL_MAX = 8;
constexpr uint8_t OVERLAY_MAX = 3;             // глубина стека оверлеев
constexpr uint8_t QUEUE_LEN = 16;              // длина очереди заданий

// Фиксированные зоны панели заголовка
enum class Zone : uint8_t {
    Wifi = 0,   // значок WiFi-модуля
    Bt,         // значок Bluetooth-модуля
    Sd,         // значок SD-карты
    Mic,        // значок микрофона
    Time,       // часы/таймер: иконка + 4 цифры с ":"
    Batt,       // батарея: уровень / внешнее питание / мигание при разряде
};

// Состояние окна. Хранится и изменяется только в Task_Display.
struct State {
    bool wifi = false;
    bool bt = false;
    bool sd = false;
    bool sdBlink = true;          // фаза мигания SD-иконки (true - видна)
    bool mic = false;
    bool charging = false;        // работа от внешнего источника питания
    uint8_t batteryLevel = 100;   // 0..100 %
    bool batteryBlink = true;     // фаза мигания при критическом разряде
    uint8_t hours = 0;
    uint8_t minutes = 0;
    bool timerMode = false;       // позиция часов показывает таймер
    bool timeBlink = true;        // фаза мигания таймера
    char lines[INFO_LINES][TEXT_MAX + 1] = {};
    char hint[TEXT_MAX + 1] = {};
    char labels[LABELS][LABEL_MAX + 1] = {};
    bool labelInv[LABELS] = {};
};

// Отрисовка оверлея поверх окна. Вызывается в контексте Task_Display;
// буфер перед вызовом очищен, draw_color = 1. sendBuffer() делает Task_Display.
using OverlayFn = void (*)(U8G2& g, void* ctx);

// Отрисовка основного окна (информационная область + панель подсказок,
// y 16..63) вместо стандартных строк/меток/подсказок. Вызывается в контексте
// Task_Display; буфер зоны очищен (чёрный фон), draw_color = 1. Панель
// заголовка (y 0..15) не затрагивается и остаётся под управлением display::.
using ContentFn = void (*)(U8G2& g, void* ctx);

// Создаёт очередь и задачу Task_Display. Вызывать один раз из setup().
bool begin();

// --- Постановка заданий из любой задачи (неблокирующая, FIFO) ---
void setFlag(Zone zone, bool on);                    // Wifi/Bt/Sd/Mic
void setSdBlink(bool on);                            // фаза мигания SD-иконки
void setBattery(uint8_t level, bool charging);
void setBatteryBlink(bool on);
void setTime(uint8_t hours, uint8_t minutes, bool timerMode = false);
void setTimeBlink(bool on);
void setInfoLine(uint8_t line, const char* text);
void setHint(const char* text);
void setLabel(uint8_t index, const char* text, bool inverted);

void redrawAll();
void redrawHeader();
void redrawZone(Zone zone);
void redrawInfo();
void redrawHint();

// --- Оверлеи: сохранить окно и нарисовать поверх; восстановить окно ---
bool pushOverlay(OverlayFn fn, void* ctx = nullptr);
bool popOverlay();

// Перерисовать верхний оверлей тем же колбэком (снимок окна не меняется):
// используется, когда содержимое диалога обновляется извне. Без оверлея -
// задание игнорируется.
void refreshOverlay();

// --- Собственный рендерер основного окна (y 16..63) ---
// setContent(fn, ctx): вместо стандартных строк/меток/подсказок зона
// отрисовывается колбэком fn (например, главное меню выбора режима).
// setContent(nullptr, ...): вернуть стандартную отрисовку.
void setContent(ContentFn fn, void* ctx = nullptr);

// Перерисовать основную зону текущим рендерером (стандартным или заданным).
void redrawContent();

// Частичное обновление зон через updateDisplayArea (по умолчанию включено);
// при отключении любое обновление выливается в полный sendBuffer (fallback).
void setPartialUpdate(bool enabled);

// --- Диагностика (для отладочного вывода) ---
UBaseType_t stackHighWaterMark();
uint32_t droppedJobs();

}  // namespace display
