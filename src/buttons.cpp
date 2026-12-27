/*
 * Task_Buttons - обработка кнопок BTN1..BTN3 (EasyButton).
 *
 * События кнопок передаются зарегистрированным обработчикам:
 *   buttons::setPressHandler - момент нажатия (wasPressed);
 *   buttons::setClickHandler - одиночное нажатие (отпускание);
 *   buttons::setHoldHandler  - удержание (>= buttons::HOLD_MS).
 */

#include "buttons.h"
#include "config.h"

#include <EasyButton.h>
#include <freertos/task.h>

namespace buttons {
namespace {

constexpr uint32_t kPollMs = 5;          // период опроса кнопок
constexpr uint32_t kDebounceMs = 35;     // антидребезг EasyButton
constexpr uint32_t kTaskStack = 3072;    // стек задачи (слова)
constexpr UBaseType_t kTaskPrio = 2;
constexpr uint8_t kButtonCount = 3;

// GPIO34/36/39 - input-only, внутренних pull-up нет; на плате стоят внешние
// pull-up, кнопки замыкают пин на GND (активный низкий уровень).
struct Button {
    EasyButton btn;
    uint8_t pin;
    const char* label;

    Button(uint8_t p, const char* text)
        : btn(p, kDebounceMs), pin(p), label(text) {}
};

Button g_buttons[kButtonCount] = {
    Button(BUTTON1, "BTN1"),
    Button(BUTTON2, "BTN2"),
    Button(BUTTON3, "BTN3"),
};

TaskHandle_t s_task = nullptr;
PressHandler s_pressHandler = nullptr;
void* s_pressCtx = nullptr;
ClickHandler s_clickHandler = nullptr;
void* s_clickCtx = nullptr;
HoldHandler s_holdHandler = nullptr;
void* s_holdCtx = nullptr;

// Периодический опрос одной кнопки; вызов строго из Task_Buttons.
void pollButton(uint8_t index) {
    g_buttons[index].btn.read();  // внутри read() срабатывают колбэки
}

void taskButtons(void* param) {
    (void)param;
    for (;;) {
        for (uint8_t i = 0; i < kButtonCount; i++) {
            pollButton(i);
            // Событие нажатия: состояние перешло в "нажато" (после дребезга)
            if (g_buttons[i].btn.wasPressed() && s_pressHandler != nullptr) {
                s_pressHandler(i, s_pressCtx);
            }
        }
        vTaskDelay(pdMS_TO_TICKS(kPollMs));
    }
}

}  // namespace

void setPressHandler(PressHandler handler, void* ctx) {
    s_pressHandler = handler;
    s_pressCtx = ctx;
}

void setClickHandler(ClickHandler handler, void* ctx) {
    s_clickHandler = handler;
    s_clickCtx = ctx;
}

void setHoldHandler(HoldHandler handler, void* ctx) {
    s_holdHandler = handler;
    s_holdCtx = ctx;
}

bool begin() {
    for (uint8_t i = 0; i < kButtonCount; i++) {
        Button& b = g_buttons[i];
        b.btn.begin();
        b.btn.onPressed([i]() {
            if (s_clickHandler != nullptr) {
                s_clickHandler(i, s_clickCtx);
            }
        });
        b.btn.onPressedFor(HOLD_MS, [i]() {
            if (s_holdHandler != nullptr) {
                s_holdHandler(i, s_holdCtx);
            }
        });
        DBG("[BTN] %s (IO%u): ready, initial=%s\r\n",
            b.label, (unsigned)b.pin, b.btn.isPressed() ? "pressed" : "released");
    }

    if (xTaskCreatePinnedToCore(taskButtons, "Buttons", kTaskStack, nullptr,
                                kTaskPrio, &s_task, CORE_SERVICE) != pdPASS) {
        s_task = nullptr;
        return false;
    }
    return true;
}

UBaseType_t stackHighWaterMark() {
    if (s_task == nullptr) {
        return 0;
    }
    return uxTaskGetStackHighWaterMark(s_task);
}

}  // namespace buttons
