/*
 * Task_Buttons - обработка кнопок BTN1..BTN3 (EasyButton) и инверсия меток
 * в информационном окне дисплея (через очередь display::setLabel()).
 */

#include "buttons.h"
#include "config.h"
#include "display.h"

#include <EasyButton.h>
#include <freertos/task.h>

namespace buttons {
namespace {

constexpr uint32_t kPollMs = 5;          // период опроса кнопок
constexpr uint32_t kDebounceMs = 35;     // антидребезг EasyButton
constexpr uint32_t kHoldMs = 800;        // порог удержания
constexpr uint32_t kDoubleClickMs = 400; // окно двойного нажатия
constexpr uint32_t kTaskStack = 3072;    // стек задачи (слова)
constexpr UBaseType_t kTaskPrio = 2;
constexpr uint8_t kButtonCount = 3;

// GPIO34/36/39 - input-only, внутренних pull-up нет; на плате стоят внешние
// pull-up, кнопки замыкают пин на GND (активный низкий уровень).
struct Button {
    EasyButton btn;
    uint8_t pin;
    const char* label;
    bool latched = false;        // постоянная инверсия: удержание / двойное нажатие
    bool shownInverted = false;  // состояние, уже отправленное на дисплей

    Button(uint8_t p, const char* text)
        : btn(p, kDebounceMs), pin(p), label(text) {}
};

Button g_buttons[kButtonCount] = {
    Button(BUTTON1, "BTN1"),
    Button(BUTTON2, "BTN2"),
    Button(BUTTON3, "BTN3"),
};

TaskHandle_t s_task = nullptr;

// Периодический опрос одной кнопки; вызов строго из Task_Buttons.
void pollButton(uint8_t index) {
    Button& b = g_buttons[index];
    const bool pressed = b.btn.read();  // внутри read() срабатывают hold/sequence колбэки

    // Надпись инвертирована: на время нажатия (одиночное нажатие) либо
    // постоянно, пока взведён латч (удержание / двойное нажатие).
    const bool inverted = b.latched || pressed;
    if (inverted != b.shownInverted) {
        b.shownInverted = inverted;
        display::setLabel(index, b.label, inverted);
    }
}

void taskButtons(void* param) {
    (void)param;
    for (;;) {
        for (uint8_t i = 0; i < kButtonCount; i++) {
            pollButton(i);
        }
        vTaskDelay(pdMS_TO_TICKS(kPollMs));
    }
}

}  // namespace

bool begin() {
    for (uint8_t i = 0; i < kButtonCount; i++) {
        Button& b = g_buttons[i];
        Button* pb = &b;  // захватываем указатель на статический элемент массива
        b.btn.begin();
        b.btn.onPressedFor(kHoldMs, [pb]() {
            pb->latched = !pb->latched;
            DBG("[BTN] %s: hold -> inverted=%d (latched)\r\n",
                pb->label, pb->latched ? 1 : 0);
        });
        b.btn.onSequence(2, kDoubleClickMs, [pb]() {
            pb->latched = !pb->latched;
            DBG("[BTN] %s: double click -> inverted=%d\r\n",
                pb->label, pb->latched ? 1 : 0);
        });
        DBG("[BTN] %s (IO%u): ready, initial=%s\r\n",
            b.label, (unsigned)b.pin, b.btn.isPressed() ? "pressed" : "released");
    }

    if (xTaskCreate(taskButtons, "Buttons", kTaskStack, nullptr,
                    kTaskPrio, &s_task) != pdPASS) {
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
