/*
 * SD-монитор (см. sd_monitor.h).
 *
 * Пока драйвер SD-карты не реализован, состояния переключаются отладочно
 * кнопкой BTN3. При состоянии ERROR иконка SD мигает через blink::ID_SD
 * (фаза: true - иконка видна, false - скрыта).
 */

#include "sd_monitor.h"
#include "blink.h"
#include "buttons.h"
#include "config.h"
#include "display.h"

namespace sd_monitor {
namespace {

constexpr uint8_t kBtnSdCycle = 2;       // BTN3 - отладочное переключение
constexpr uint32_t kBlinkHalfMs = 500;   // полупериод мигания SD-иконки

CardState s_state = CardState::Absent;

// Колбэк фазы мигания (вызывается из Task_Blink).
void onBlink(bool phase, void* ctx) {
    (void)ctx;
    display::setSdBlink(phase);
}

// Применяет состояние карты к индикации на дисплее.
void applyState(CardState st) {
    s_state = st;
    switch (st) {
    case CardState::Absent:
        blink::unsubscribe(blink::ID_SD);
        display::setFlag(display::Zone::Sd, false);
        DBG("[SD] state=ABSENT (card removed)\r\n");
        break;
    case CardState::Present:
        blink::unsubscribe(blink::ID_SD);
        display::setSdBlink(true);
        display::setFlag(display::Zone::Sd, true);
        DBG("[SD] state=PRESENT (card OK)\r\n");
        break;
    case CardState::Error:
        display::setFlag(display::Zone::Sd, true);
        blink::subscribe(blink::ID_SD, kBlinkHalfMs, onBlink);
        DBG("[SD] state=ERROR (blinking)\r\n");
        break;
    }
}

// Обработчик нажатий кнопок: BTN3 циклически переключает состояние карты.
void onButtonClick(uint8_t index, void* ctx) {
    (void)ctx;
    if (index != kBtnSdCycle) {
        return;
    }
    switch (s_state) {
    case CardState::Absent:  applyState(CardState::Present); break;
    case CardState::Present: applyState(CardState::Error);   break;
    case CardState::Error:   applyState(CardState::Absent);  break;
    }
}

}  // namespace

bool begin() {
    // Обработчик кнопок принадлежит главному меню (main_menu); состояние карты
    // переключается вручную через cycleState() (отладка) или драйвером SD (Этап 2).
    applyState(CardState::Absent);
    return true;
}

CardState state() {
    return s_state;
}

void cycleState() {
    onButtonClick(kBtnSdCycle, nullptr);
}

}  // namespace sd_monitor