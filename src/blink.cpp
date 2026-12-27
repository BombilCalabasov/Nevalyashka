/*
 * Task_Blink - общесистемная задача-мигалка (см. blink.h).
 *
 * Реализация: статический реестр подписчиков (слоты 0..MAX_SUBSCRIBERS-1),
 * задача опрашивает их с шагом kTickMs и вызывает колбэки тех, у кого
 * наступило время переключения фазы. Реестр защищён критической секцией;
 * колбэки вызываются вне критической секции.
 */

#include "blink.h"
#include "config.h"

#include <freertos/task.h>

namespace blink {
namespace {

constexpr uint32_t kTickMs = 10;       // шаг опроса таймера (мс)
constexpr uint32_t kIdleSleepMs = 100; // сон без активных подписчиков (мс)
constexpr uint32_t kTaskStack = 2048;  // стек задачи (слова)
constexpr UBaseType_t kTaskPrio = 1;

struct Subscriber {
    bool active = false;
    uint32_t halfPeriodMs = 0;
    TickType_t nextToggle = 0;  // время следующего переключения фазы (тики)
    bool phase = false;
    Callback cb = nullptr;
    void* ctx = nullptr;
};

Subscriber s_subs[MAX_SUBSCRIBERS];
portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
TaskHandle_t s_task = nullptr;
volatile bool s_enabled = true;

// Снимок «кто готов сработать» для вызова колбэков вне критической секции.
struct Fired {
    Callback cb;
    void* ctx;
    bool phase;
};
Fired s_fired[MAX_SUBSCRIBERS];

// Обработка подписчиков: переключение фазы наступившим + сбор снимка.
// Возвращает число готовых колбэков.
uint8_t collectFired() {
    const TickType_t now = xTaskGetTickCount();
    uint8_t count = 0;
    portENTER_CRITICAL(&s_mux);
    for (uint8_t i = 0; i < MAX_SUBSCRIBERS; i++) {
        Subscriber& s = s_subs[i];
        if (!s.active || s.cb == nullptr) {
            continue;
        }
        if (static_cast<int32_t>(now - s.nextToggle) >= 0) {
            s.phase = !s.phase;
            s.nextToggle = now + pdMS_TO_TICKS(s.halfPeriodMs);
            s_fired[count].cb = s.cb;
            s_fired[count].ctx = s.ctx;
            s_fired[count].phase = s.phase;
            count++;
        }
    }
    portEXIT_CRITICAL(&s_mux);
    return count;
}

// Время до ближайшего переключения фазы (0 - если уже наступило).
TickType_t waitUntilNextToggle() {
    const TickType_t now = xTaskGetTickCount();
    TickType_t wait = pdMS_TO_TICKS(kIdleSleepMs);
    portENTER_CRITICAL(&s_mux);
    for (uint8_t i = 0; i < MAX_SUBSCRIBERS; i++) {
        const Subscriber& s = s_subs[i];
        if (!s.active || s.cb == nullptr) {
            continue;
        }
        if (static_cast<int32_t>(s.nextToggle - now) <= 0) {
            wait = 0;
            break;
        }
        const TickType_t remain = s.nextToggle - now;
        if (remain < wait) {
            wait = remain;
        }
    }
    portEXIT_CRITICAL(&s_mux);
    return wait;
}

void taskBlink(void* param) {
    (void)param;
    for (;;) {
        if (s_enabled) {
            const uint8_t count = collectFired();
            for (uint8_t i = 0; i < count; i++) {
                s_fired[i].cb(s_fired[i].phase, s_fired[i].ctx);
            }
            const TickType_t wait = waitUntilNextToggle();
            if (wait > 0) {
                // Сон до ближайшего переключения фазы; разбуживается
                // subscribe()/start() через xTaskNotifyGive().
                xTaskNotifyWait(0, 0, nullptr, wait);
            }
        } else {
            vTaskDelay(pdMS_TO_TICKS(kIdleSleepMs));
        }
    }
}

}  // namespace

bool begin() {
    if (s_task != nullptr) {
        return true;
    }
    if (xTaskCreatePinnedToCore(taskBlink, "Blink", kTaskStack, nullptr, kTaskPrio,
                                &s_task, CORE_SERVICE) != pdPASS) {
        s_task = nullptr;
        DBG("[BLINK] ERROR: task creation failed\r\n");
        return false;
    }
    return true;
}

bool subscribe(uint8_t id, uint32_t halfPeriodMs, Callback cb, void* ctx) {
    if (id >= MAX_SUBSCRIBERS || cb == nullptr || halfPeriodMs == 0) {
        return false;
    }
    portENTER_CRITICAL(&s_mux);
    Subscriber& s = s_subs[id];
    s.active = true;
    s.halfPeriodMs = halfPeriodMs;
    s.phase = true;
    s.nextToggle = xTaskGetTickCount() + pdMS_TO_TICKS(halfPeriodMs);
    s.cb = cb;
    s.ctx = ctx;
    portEXIT_CRITICAL(&s_mux);

    // Начальная фаза - сразу, не дожидаясь первого тика.
    cb(true, ctx);
    // Разбудить задачу, чтобы она не проспала до конца старого сна.
    if (s_task != nullptr) {
        xTaskNotifyGive(s_task);
    }
    return true;
}

void unsubscribe(uint8_t id) {
    if (id >= MAX_SUBSCRIBERS) {
        return;
    }
    portENTER_CRITICAL(&s_mux);
    s_subs[id].active = false;
    s_subs[id].cb = nullptr;
    portEXIT_CRITICAL(&s_mux);
}

void stop() {
    s_enabled = false;
}

void start() {
    s_enabled = true;
    if (s_task != nullptr) {
        xTaskNotifyGive(s_task);
    }
}

UBaseType_t stackHighWaterMark() {
    if (s_task == nullptr) {
        return 0;
    }
    return uxTaskGetStackHighWaterMark(s_task);
}

}  // namespace blink