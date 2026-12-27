/*
 * Подсистема дисплея TTGO T-Audio (docs/display_subsystem.txt).
 *
 * Task_Display - единственный владелец u8g2 и состояния окна. Остальные
 * задачи общаются с ней только через очередь заданий FreeRTOS.
 *
 * Разметка экрана 128x64:
 *   y 0..15   - панель заголовка (инверсная): Wifi, Bt, Sd, Mic | Time | Batt
 *   y 16..55  - информационное окно (4 строки 6x10 + зоны меток BTN1..3)
 *   y 56..63  - панель подсказок (шрифт 5x8)
 *
 * Единицы частичного обновления u8g2_UpdateDisplayArea(): tx/tw - колонки
 * по 8 px (0..15), ty/th - страницы по 8 px (0..7).
 */

#include "display.h"
#include "config.h"
#include "icons.h"

#include <stdio.h>
#include <string.h>

#include <freertos/task.h>

namespace display {
namespace {

constexpr uint8_t TILE = 8;
constexpr uint8_t TILES_X = WIDTH / TILE;                 // 16
constexpr uint8_t HEADER_TY = 0;
constexpr uint8_t HEADER_TH = HEADER_H / TILE;            // 2
constexpr uint8_t INFO_TY = HEADER_H / TILE;              // 2
constexpr uint8_t INFO_TH = (HINT_Y - HEADER_H) / TILE;   // 5
constexpr uint8_t HINT_TY = HINT_Y / TILE;                // 7
constexpr uint8_t HINT_TH = HINT_H / TILE;                // 1

// Зоны меток BTN1..BTN3 (демо обработки кнопок) в информационном окне
struct Rect {
    uint8_t x;
    uint8_t w;
};
constexpr Rect kLabelZone[LABELS] = {{0, 48}, {48, 48}, {96, 32}};
constexpr uint8_t kLabelTextX[LABELS] = {12, 60, 100};
constexpr uint8_t kLabelBaseY = 36;    // базовая линия надписи (строки 24..39)
constexpr uint8_t kLabelZoneY = 24;
constexpr uint8_t kLabelZoneH = 16;
constexpr uint8_t kLabelTy = kLabelZoneY / TILE;          // 3

// Базовые линии строк информационного окна (шрифт 6x10, ascent 7, descent 2)
constexpr uint8_t kInfoBaseY = HEADER_H + 8;              // 24, далее +10

// Базовые линии/координаты панели подсказок (шрифт 5x8, ascent 6)
constexpr uint8_t kHintBaseY = HINT_Y + 6;                // 62

// Глифы open_iconic_all_2x (2x = 16x16 px): код = 64 + индекс иконки
// в наборе open-iconic (алфавитный порядок). Значок SD-карты в наборе
// отсутствует - используется кастомная иконка icons::icon_SD (icons.h).
constexpr uint16_t GLYPH_WIFI = 0x119;
constexpr uint16_t GLYPH_BT = 0x05E;
constexpr uint16_t GLYPH_MIC = 0x0DC;
constexpr uint16_t GLYPH_CLOCK = 0x07B;
constexpr uint16_t GLYPH_BATT_FULL = 0x05B;
constexpr uint16_t GLYPH_BATT_EMPTY = 0x05A;

// Порог заряда для показа «пустой» батареи и критического мигания
constexpr uint8_t BATT_LOW_PCT = 15;
constexpr uint8_t BATT_FULL_PCT = 50;

// --- Типы заданий очереди ---
enum class JobType : uint8_t {
    Init,
    RedrawAll,
    RedrawHeader,
    RedrawZone,
    RedrawInfo,
    RedrawHint,
    SetFlag,
    SetSdBlink,
    SetBattery,
    SetBatteryBlink,
    SetTime,
    SetTimeBlink,
    SetInfoLine,
    SetHint,
    SetLabel,
    SetContent,
    RedrawContent,
    PushOverlay,
    PopOverlay,
    RefreshOverlay,
};

struct Job {
    JobType type;                 // тип задания
    uint8_t a;                    // зона / номер строки / индекс метки / часы
    uint8_t b;                    // минуты
    uint8_t c;                    // резерв
    bool flag;                    // вкл/выкл, инверсия, timerMode
    char text[TEXT_MAX + 1];      // текстовая нагрузка
    OverlayFn fn;                 // колбэк оверлея
    void* ctx;                    // контекст оверлея
};

// Сохранённое окно для стека оверлеев (буфер u8g2 + состояние окна).
// Колбэк и контекст нужны для повторной отрисовки оверлея (refreshOverlay).
struct Snapshot {
    State state;
    OverlayFn fn;
    void* ctx;
    uint8_t buf[WIDTH * HEIGHT / 8];   // 1024 байта: 128x64 / 8
};

// --- Объекты подсистемы (принадлежат Task_Display) ---
U8G2_SH1106_128X64_NONAME_F_SW_I2C g_u8g2(U8G2_R0, DISPLAY_I2C_SCL, DISPLAY_I2C_SDA, U8X8_PIN_NONE);

QueueHandle_t s_queue = nullptr;
TaskHandle_t s_task = nullptr;
State s_state;
Snapshot s_overlays[OVERLAY_MAX];
uint8_t s_overlayDepth = 0;
bool s_partialUpdate = true;
uint32_t s_dropped = 0;

// Собственный рендерер основной зоны (y 16..63); nullptr - стандартная отрисовка
ContentFn s_content = nullptr;
void* s_contentCtx = nullptr;

// Стек задачи в БАЙТАХ (ESP-IDF StackType_t = uint8_t): u8g2 + SW I2C +
// колбэки отрисовки (renderMenu / renderSettingsStub со snprintf).
constexpr uint32_t kDisplayTaskStack = 8192;
constexpr UBaseType_t kDisplayTaskPrio = 2;

// ============================================================================
// Постановка заданий в очередь (вызывается из любых задач)
// ============================================================================
Job makeJob(JobType type) {
    Job j;
    j.type = type;
    j.a = 0;
    j.b = 0;
    j.c = 0;
    j.flag = false;
    j.text[0] = '\0';
    j.fn = nullptr;
    j.ctx = nullptr;
    return j;
}

bool enqueue(const Job& job) {
    if (s_queue == nullptr) {
        return false;
    }
    if (xQueueSend(s_queue, &job, 0) != pdTRUE) {
        s_dropped++;
        DBG("[DISP] queue full: job type=%u dropped (total %lu)\r\n",
            (unsigned)job.type, (unsigned long)s_dropped);
        return false;
    }
    return true;
}

// ============================================================================
// Отрисовка (только в контексте Task_Display)
// ============================================================================

// Отправка области буфера на экран. Частичное обновление - updateDisplayArea;
// при отключённом частичном обновлении (fallback) - полный sendBuffer.
void flushArea(uint8_t tx, uint8_t ty, uint8_t tw, uint8_t th) {
    if (s_partialUpdate) {
        g_u8g2.updateDisplayArea(tx, ty, tw, th);
    } else {
        g_u8g2.sendBuffer();
    }
}

void zoneRect(Zone zone, uint8_t& x, uint8_t& w) {
    switch (zone) {
    case Zone::Wifi: x = 0;   w = 16; break;
    case Zone::Bt:   x = 16;  w = 16; break;
    case Zone::Sd:   x = 32;  w = 16; break;
    case Zone::Mic:  x = 48;  w = 16; break;
    case Zone::Time: x = 64;  w = 48; break;
    case Zone::Batt: x = 112; w = 16; break;
    default:         x = 0;   w = 0;  break;
    }
}

// Значок open_iconic 16x16: базовая линия - нижний левый угол иконки
void drawIcon(uint8_t x, uint16_t glyph) {
    g_u8g2.setFont(u8g2_font_open_iconic_all_2x_t);
    g_u8g2.drawGlyph(x, HEADER_H, glyph);
}

// Содержимое зоны заголовка текущим цветом рисования (0 - на инверсном фоне)
void drawZoneContent(Zone zone) {
    switch (zone) {
    case Zone::Wifi:
        if (s_state.wifi) drawIcon(0, GLYPH_WIFI);
        break;
    case Zone::Bt:
        if (s_state.bt) drawIcon(16, GLYPH_BT);
        break;
    case Zone::Sd:
        if (s_state.sd && s_state.sdBlink) {
            // Фон заголовка инверсный (светлый): рисуем тёмные (0) биты
            // иконки текущим цветом рисования (0).
            icons::drawXbm(g_u8g2, 32, 0, icons::icon_SD, 16, 16, true);
        }
        break;
    case Zone::Mic:
        if (s_state.mic) drawIcon(48, GLYPH_MIC);
        break;
    case Zone::Time: {
        if (s_state.timerMode && !s_state.timeBlink) {
            break;  // при индикации таймера позиция мигает
        }
        drawIcon(64, GLYPH_CLOCK);
        char buf[8];
        snprintf(buf, sizeof(buf), "%02u:%02u",
                 (unsigned)(s_state.hours % 100), (unsigned)(s_state.minutes % 100));
        g_u8g2.setFont(u8g2_font_6x10_tf);
        g_u8g2.drawStr(80, 12, buf);   // 5 симв. x 6 px = 30 px (80..109)
        break;
    }
    case Zone::Batt: {
        uint16_t glyph = GLYPH_BATT_EMPTY;
        bool show = true;
        if (s_state.charging) {
            glyph = GLYPH_BATT_FULL;          // работа от внешнего питания
        } else if (s_state.batteryLevel < BATT_LOW_PCT) {
            show = s_state.batteryBlink;      // критический разряд - моргает
        } else if (s_state.batteryLevel >= BATT_FULL_PCT) {
            glyph = GLYPH_BATT_FULL;
        }
        if (show) {
            drawIcon(112, glyph);
        }
        break;
    }
    default:
        break;
    }
}

// Содержимое метки BTN1..BTN3: обычное (светлый текст) или инверсное
void drawLabelContent(uint8_t index) {
    if (index >= LABELS || s_state.labels[index][0] == '\0') {
        return;
    }
    const uint8_t tx = kLabelTextX[index];
    g_u8g2.setFont(u8g2_font_6x10_tf);
    if (s_state.labelInv[index]) {
        g_u8g2.setDrawColor(1);
        g_u8g2.drawBox(tx - 2, kLabelZoneY + 2, 28, kLabelZoneH - 2);
        g_u8g2.setDrawColor(0);
        g_u8g2.drawStr(tx, kLabelBaseY, s_state.labels[index]);
        g_u8g2.setDrawColor(1);
    } else {
        g_u8g2.setDrawColor(1);
        g_u8g2.drawStr(tx, kLabelBaseY, s_state.labels[index]);
    }
}

// Полная перерисовка панели заголовка (инверсный фон + все зоны)
void redrawHeaderNow() {
    g_u8g2.setDrawColor(1);
    g_u8g2.drawBox(0, 0, WIDTH, HEADER_H);
    g_u8g2.setDrawColor(0);
    for (uint8_t z = 0; z <= static_cast<uint8_t>(Zone::Batt); z++) {
        drawZoneContent(static_cast<Zone>(z));
    }
    flushArea(0, HEADER_TY, TILES_X, HEADER_TH);
}

// Частичная перерисовка одной зоны заголовка
void redrawZoneNow(Zone zone) {
    uint8_t x = 0, w = 0;
    zoneRect(zone, x, w);
    if (w == 0) {
        return;
    }
    g_u8g2.setDrawColor(1);
    g_u8g2.drawBox(x, 0, w, HEADER_H);
    g_u8g2.setDrawColor(0);
    drawZoneContent(zone);
    flushArea(x / TILE, HEADER_TY, w / TILE, HEADER_TH);
}

// Полная перерисовка информационного окна (строки + метки)
void redrawInfoNow() {
    if (s_content != nullptr) {
        return;  // основную зону рисует собственный рендерер
    }
    g_u8g2.setDrawColor(0);
    g_u8g2.drawBox(0, HEADER_H, WIDTH, HINT_Y - HEADER_H);
    g_u8g2.setDrawColor(1);
    g_u8g2.setFont(u8g2_font_6x10_tf);
    for (uint8_t i = 0; i < INFO_LINES; i++) {
        if (s_state.lines[i][0] != '\0') {
            g_u8g2.drawStr(0, kInfoBaseY + i * 10, s_state.lines[i]);
        }
    }
    for (uint8_t i = 0; i < LABELS; i++) {
        drawLabelContent(i);
    }
    flushArea(0, INFO_TY, TILES_X, INFO_TH);
}

// Частичная перерисовка одной метки (фиксированная зона 48/48/32 px)
void redrawLabelNow(uint8_t index) {
    if (index >= LABELS || s_content != nullptr) {
        return;  // основную зону рисует собственный рендерер
    }
    const Rect r = kLabelZone[index];
    g_u8g2.setDrawColor(0);
    g_u8g2.drawBox(r.x, kLabelZoneY, r.w, kLabelZoneH);
    g_u8g2.setDrawColor(1);
    drawLabelContent(index);
    flushArea(r.x / TILE, kLabelTy, r.w / TILE, kLabelZoneH / TILE);
}

// Перерисовка панели подсказок (зона y 56..63)
void redrawHintNow() {
    if (s_content != nullptr) {
        return;  // основную зону рисует собственный рендерер
    }
    g_u8g2.setDrawColor(0);
    g_u8g2.drawBox(0, HINT_Y, WIDTH, HINT_H);
    g_u8g2.setDrawColor(1);
    g_u8g2.setFont(u8g2_font_5x8_tf);
    if (s_state.hint[0] != '\0') {
        g_u8g2.drawStr(0, kHintBaseY, s_state.hint);
    }
    flushArea(0, HINT_TY, TILES_X, HINT_TH);
}

// Перерисовка основной зоны (y 16..63): стандартная (строки + метки +
// подсказки) либо заданная колбэком s_content (например, главное меню).
void redrawContentNow() {
    if (s_content == nullptr) {
        redrawInfoNow();
        redrawHintNow();
        return;
    }
    g_u8g2.setDrawColor(0);
    g_u8g2.drawBox(0, HEADER_H, WIDTH, HEIGHT - HEADER_H);
    g_u8g2.setDrawColor(1);
    s_content(g_u8g2, s_contentCtx);
    flushArea(0, INFO_TY, TILES_X, INFO_TH + HINT_TH);
}

// Полная перерисовка всего окна (заголовок + основная зона)
void redrawAllNow() {
    g_u8g2.clearBuffer();
    g_u8g2.setDrawColor(1);
    redrawHeaderNow();
    redrawContentNow();
}

// ============================================================================
// Оверлеи: сохранение окна перед рисованием поверх и восстановление
// ============================================================================
void pushOverlayNow(OverlayFn fn, void* ctx) {
    if (s_overlayDepth >= OVERLAY_MAX) {
        DBG("[DISP] overlay stack full (%u)\r\n", (unsigned)s_overlayDepth);
        return;
    }
    Snapshot& snap = s_overlays[s_overlayDepth];
    snap.state = s_state;
    snap.fn = fn;
    snap.ctx = ctx;
    memcpy(snap.buf, g_u8g2.getBufferPtr(), sizeof(snap.buf));
    s_overlayDepth++;

    g_u8g2.clearBuffer();
    g_u8g2.setDrawColor(1);
    if (fn != nullptr) {
        fn(g_u8g2, ctx);
    }
    g_u8g2.sendBuffer();
    DBG("[DISP] overlay pushed, depth=%u\r\n", (unsigned)s_overlayDepth);
}

// Повторная отрисовка верхнего оверлея тем же колбэком (снимок окна не
// трогается): нужен, когда содержимое диалога обновляется извне, например
// показаниями монитора питания в окне настроек.
void refreshOverlayNow() {
    if (s_overlayDepth == 0) {
        return;
    }
    const Snapshot& snap = s_overlays[s_overlayDepth - 1];
    g_u8g2.clearBuffer();
    g_u8g2.setDrawColor(1);
    if (snap.fn != nullptr) {
        snap.fn(g_u8g2, snap.ctx);
    }
    g_u8g2.sendBuffer();
}

void popOverlayNow() {
    if (s_overlayDepth == 0) {
        DBG("[DISP] overlay stack empty\r\n");
        return;
    }
    s_overlayDepth--;
    const Snapshot& snap = s_overlays[s_overlayDepth];
    s_state = snap.state;
    memcpy(g_u8g2.getBufferPtr(), snap.buf, sizeof(snap.buf));
    g_u8g2.sendBuffer();
    DBG("[DISP] overlay popped, depth=%u\r\n", (unsigned)s_overlayDepth);
}

// ============================================================================
// Обработка задания (в контексте Task_Display)
// ============================================================================
void handleJob(const Job& job) {
    // Пока показан оверлей, обновления базового окна подавляются:
    // буфер и состояние восстановятся из снимка при popOverlay().
    // Исключение - перерисовка самого оверлея (RefreshOverlay).
    if (s_overlayDepth > 0 && job.type != JobType::PushOverlay &&
        job.type != JobType::PopOverlay &&
        job.type != JobType::RefreshOverlay) {
        return;
    }

    switch (job.type) {
    case JobType::Init:
        g_u8g2.begin();
        redrawAllNow();
        break;
    case JobType::RedrawAll:
        redrawAllNow();
        break;
    case JobType::RedrawHeader:
        redrawHeaderNow();
        break;
    case JobType::RedrawZone:
        redrawZoneNow(static_cast<Zone>(job.a));
        break;
    case JobType::RedrawInfo:
        redrawInfoNow();
        break;
    case JobType::RedrawHint:
        redrawHintNow();
        break;
    case JobType::SetFlag: {
        const Zone zone = static_cast<Zone>(job.a);
        switch (zone) {
        case Zone::Wifi: s_state.wifi = job.flag; break;
        case Zone::Bt:   s_state.bt = job.flag; break;
        case Zone::Sd:   s_state.sd = job.flag; break;
        case Zone::Mic:  s_state.mic = job.flag; break;
        default:         return;
        }
        redrawZoneNow(zone);
        break;
    }
    case JobType::SetSdBlink:
        s_state.sdBlink = job.flag;
        redrawZoneNow(Zone::Sd);
        break;
    case JobType::SetBattery:
        s_state.batteryLevel = job.a;
        s_state.charging = job.flag;
        redrawZoneNow(Zone::Batt);
        break;
    case JobType::SetBatteryBlink:
        s_state.batteryBlink = job.flag;
        redrawZoneNow(Zone::Batt);
        break;
    case JobType::SetTime:
        s_state.hours = job.a;
        s_state.minutes = job.b;
        s_state.timerMode = job.flag;
        redrawZoneNow(Zone::Time);
        break;
    case JobType::SetTimeBlink:
        s_state.timeBlink = job.flag;
        redrawZoneNow(Zone::Time);
        break;
    case JobType::SetInfoLine:
        if (job.a < INFO_LINES) {
            strncpy(s_state.lines[job.a], job.text, TEXT_MAX);
            s_state.lines[job.a][TEXT_MAX] = '\0';
            redrawInfoNow();
        }
        break;
    case JobType::SetHint:
        strncpy(s_state.hint, job.text, TEXT_MAX);
        s_state.hint[TEXT_MAX] = '\0';
        redrawHintNow();
        break;
    case JobType::SetLabel:
        if (job.a < LABELS) {
            strncpy(s_state.labels[job.a], job.text, LABEL_MAX);
            s_state.labels[job.a][LABEL_MAX] = '\0';
            s_state.labelInv[job.a] = job.flag;
            redrawLabelNow(job.a);
        }
        break;
    case JobType::SetContent:
        s_content = job.fn;
        s_contentCtx = job.ctx;
        redrawContentNow();
        break;
    case JobType::RedrawContent:
        redrawContentNow();
        break;
    case JobType::PushOverlay:
        pushOverlayNow(job.fn, job.ctx);
        break;
    case JobType::PopOverlay:
        popOverlayNow();
        break;
    case JobType::RefreshOverlay:
        refreshOverlayNow();
        break;
    default:
        break;
    }
}

void taskDisplay(void* param) {
    (void)param;
    Job job;
    for (;;) {
        if (xQueueReceive(s_queue, &job, portMAX_DELAY) == pdTRUE) {
            handleJob(job);
        }
    }
}

}  // namespace

// ============================================================================
// Публичный API
// ============================================================================
bool begin() {
    if (s_queue != nullptr) {
        return true;
    }
    s_queue = xQueueCreate(QUEUE_LEN, sizeof(Job));
    if (s_queue == nullptr) {
        return false;
    }
    if (xTaskCreatePinnedToCore(taskDisplay, "Display", kDisplayTaskStack, nullptr,
                                kDisplayTaskPrio, &s_task, CORE_SERVICE) != pdPASS) {
        vQueueDelete(s_queue);
        s_queue = nullptr;
        s_task = nullptr;
        return false;
    }
    // Первое задание очереди - инициализация u8g2 (begin + полная отрисовка)
    const Job init = makeJob(JobType::Init);
    enqueue(init);
    return true;
}

void setFlag(Zone zone, bool on) {
    if (zone != Zone::Wifi && zone != Zone::Bt && zone != Zone::Sd && zone != Zone::Mic) {
        return;
    }
    Job j = makeJob(JobType::SetFlag);
    j.a = static_cast<uint8_t>(zone);
    j.flag = on;
    enqueue(j);
}

void setSdBlink(bool on) {
    Job j = makeJob(JobType::SetSdBlink);
    j.flag = on;
    enqueue(j);
}

void setBattery(uint8_t level, bool charging) {
    Job j = makeJob(JobType::SetBattery);
    j.a = (level > 100) ? 100 : level;
    j.flag = charging;
    enqueue(j);
}

void setBatteryBlink(bool on) {
    Job j = makeJob(JobType::SetBatteryBlink);
    j.flag = on;
    enqueue(j);
}

void setTime(uint8_t hours, uint8_t minutes, bool timerMode) {
    Job j = makeJob(JobType::SetTime);
    j.a = hours;
    j.b = minutes;
    j.flag = timerMode;
    enqueue(j);
}

void setTimeBlink(bool on) {
    Job j = makeJob(JobType::SetTimeBlink);
    j.flag = on;
    enqueue(j);
}

void setInfoLine(uint8_t line, const char* text) {
    if (line >= INFO_LINES) {
        return;
    }
    Job j = makeJob(JobType::SetInfoLine);
    j.a = line;
    if (text != nullptr) {
        strncpy(j.text, text, TEXT_MAX);
        j.text[TEXT_MAX] = '\0';
    }
    enqueue(j);
}

void setHint(const char* text) {
    Job j = makeJob(JobType::SetHint);
    if (text != nullptr) {
        strncpy(j.text, text, TEXT_MAX);
        j.text[TEXT_MAX] = '\0';
    }
    enqueue(j);
}

void setLabel(uint8_t index, const char* text, bool inverted) {
    if (index >= LABELS) {
        return;
    }
    Job j = makeJob(JobType::SetLabel);
    j.a = index;
    j.flag = inverted;
    if (text != nullptr) {
        strncpy(j.text, text, LABEL_MAX);
        j.text[LABEL_MAX] = '\0';
    }
    enqueue(j);
}

void redrawAll() {
    enqueue(makeJob(JobType::RedrawAll));
}

void redrawHeader() {
    enqueue(makeJob(JobType::RedrawHeader));
}

void redrawZone(Zone zone) {
    Job j = makeJob(JobType::RedrawZone);
    j.a = static_cast<uint8_t>(zone);
    enqueue(j);
}

void redrawInfo() {
    enqueue(makeJob(JobType::RedrawInfo));
}

void redrawHint() {
    enqueue(makeJob(JobType::RedrawHint));
}

bool pushOverlay(OverlayFn fn, void* ctx) {
    Job j = makeJob(JobType::PushOverlay);
    j.fn = fn;
    j.ctx = ctx;
    return enqueue(j);
}

bool popOverlay() {
    return enqueue(makeJob(JobType::PopOverlay));
}

void refreshOverlay() {
    enqueue(makeJob(JobType::RefreshOverlay));
}

void setContent(ContentFn fn, void* ctx) {
    Job j = makeJob(JobType::SetContent);
    j.fn = fn;
    j.ctx = ctx;
    enqueue(j);
}

void redrawContent() {
    enqueue(makeJob(JobType::RedrawContent));
}

void setPartialUpdate(bool enabled) {
    s_partialUpdate = enabled;
}

UBaseType_t stackHighWaterMark() {
    if (s_task == nullptr) {
        return 0;
    }
    return uxTaskGetStackHighWaterMark(s_task);
}

uint32_t droppedJobs() {
    return s_dropped;
}

}  // namespace display
