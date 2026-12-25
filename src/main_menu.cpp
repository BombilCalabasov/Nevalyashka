/*
 * Главное меню выбора режима работы (см. main_menu.h, docs/UI_logic.md).
 *
 * Рендер основного окна выполняется в Task_Display через display::setContent():
 * иконка режима 40x40 (icons.h), подпись шрифтом 5x8, стрелки 16x16
 * (u8g2_font_open_iconic_all_2x_t: 110 - "<", 111 - ">").
 * Стрелка [<]/[>] инвертируется на время нажатия кнопки (визуальное
 * подтверждение), переключение режима - при отпускании.
 *
 * Заглушки режимов рисуются поверх всего экрана через display::pushOverlay()
 * (диалог может перекрывать заголовок и подсказки - docs/display_subsystem.txt).
 */

#include "main_menu.h"
#include "config.h"
#include "buttons.h"
#include "display.h"
#include "icons.h"

namespace main_menu {
namespace {

// Режимы (порядок по docs/UI_logic.md: WorkingMode 1..4)
struct Mode {
    const char* name;
    const unsigned char* bitmap;
};

constexpr uint8_t MODE_COUNT = 4;
const Mode kModes[MODE_COUNT] = {
    {"Internet Radio",    icons::menu_bitmap_InternetRadio},
    {"Bluetooth Speaker", icons::menu_bitmap_BTSpeaker},
    {"SD-Card Player",    icons::menu_bitmap_SDPlayer},
    {"Baby Sitter",       icons::menu_bitmap_BabySitter},
};

// Индексы кнопок (см. docs/UI_Buttons_behavior.md)
constexpr uint8_t BTN_NEXT = 0;   // BTN1 [>]
constexpr uint8_t BTN_PREV = 1;   // BTN2 [<]
constexpr uint8_t BTN_SELECT = 2; // BTN3 [*]

// Тип открытого экрана
enum class Screen : uint8_t {
    Menu = 0,  // главное меню
    ModeStub,  // заглушка выбранного режима
    SettingsStub,  // заглушка меню общих настроек
};

uint8_t s_current = 0;
Screen s_screen = Screen::Menu;

// Инверсия стрелок на время нажатия [<]/[>] (визуальное подтверждение)
bool s_leftInv = false;
bool s_rightInv = false;

// Геометрия: иконка 40x40 в зоне y16..55, подпись 5x8 (базовая 62),
// стрелки 16x16 по краям (базовая 44, занимают y 28..43).
constexpr int16_t ICON_W = 40;
constexpr int16_t ICON_H = 40;
constexpr int16_t ICON_X = (display::WIDTH - ICON_W) / 2;  // 44
constexpr int16_t ICON_Y = display::HEADER_H;              // 16
constexpr int16_t ARROW_BASE_Y = 44;
constexpr int16_t ARROW_LEFT_X = 2;
constexpr int16_t ARROW_RIGHT_X = display::WIDTH - 16 - 2;  // 110
constexpr int16_t LABEL_BASE_Y = 62;

// Коды глифов open_iconic_all_2x (сплошные треугольники 16x16)
constexpr uint16_t GLYPH_ARROW_LEFT = 110;   // caret-left 0x6E
constexpr uint16_t GLYPH_ARROW_RIGHT = 111;  // caret-right 0x6F

// Стрелка 16x16: обычный вид (белый глиф) либо инвертированный (белый фон,
// чёрный глиф) - подтверждение нажатия кнопки [<]/[>]
void drawArrow(U8G2& g, int16_t x, uint16_t glyph, bool inverted) {
    if (inverted) {
        g.setDrawColor(1);
        g.drawBox(x, ARROW_BASE_Y - 16, 16, 16);
        g.setDrawColor(0);
        g.drawGlyph(x, ARROW_BASE_Y, glyph);
        g.setDrawColor(1);
    } else {
        g.setDrawColor(1);
        g.drawGlyph(x, ARROW_BASE_Y, glyph);
    }
}

// Рендерер главного меню (вызывается из Task_Display)
void renderMenu(U8G2& g, void* ctx) {
    (void)ctx;
    const Mode& mode = kModes[s_current];

    // Иконка режима: 0-биты = тёмный контур на тёмном фоне (invert=true рисует 0-биты),
    // MSB=left (меню-иконки 40x40 используют MSB-first формат)
    icons::drawXbm(g, ICON_X, ICON_Y, mode.bitmap, ICON_W, ICON_H, true, true);

    // Стрелки по краям экрана (open_iconic_all_2x, 16x16);
    // инвертируются на время нажатия [<]/[>]
    g.setFont(u8g2_font_open_iconic_all_2x_t);
    drawArrow(g, ARROW_LEFT_X, GLYPH_ARROW_LEFT, s_leftInv);
    drawArrow(g, ARROW_RIGHT_X, GLYPH_ARROW_RIGHT, s_rightInv);

    // Подпись режима по центру (шрифт 5x8)
    g.setFont(u8g2_font_5x8_tf);
    const int16_t w = g.getStrWidth(mode.name);
    g.drawStr((display::WIDTH - w) / 2, LABEL_BASE_Y, mode.name);
}

// Заглушка выбранного режима: окно в рамке с названием
void renderModeStub(U8G2& g, void* ctx) {
    (void)ctx;
    g.setFont(u8g2_font_6x10_tf);
    const char* name = kModes[s_current].name;
    const int16_t w = g.getStrWidth(name);
    g.drawFrame(8, 16, 112, 32);
    g.drawStr((display::WIDTH - w) / 2, 36, name);
}

// Заглушка меню общих настроек
void renderSettingsStub(U8G2& g, void* ctx) {
    (void)ctx;
    g.setFont(u8g2_font_6x10_tf);
    const char* title = "Device Settings";
    const int16_t w = g.getStrWidth(title);
    g.drawFrame(8, 8, 112, 48);
    g.drawStr((display::WIDTH - w) / 2, 24, title);
    g.setFont(u8g2_font_5x8_tf);
    g.drawStr(16, 44, "[*-] back");
}

// Нажатие кнопки (контекст Task_Buttons): инвертировать стрелку [<]/[>]
// на время удержания кнопки (визуальное подтверждение нажатия)
void onPress(uint8_t index, void* ctx) {
    (void)ctx;
    if (s_screen != Screen::Menu) {
        return;  // пока открыта заглушка, кнопки меню игнорируются
    }
    switch (index) {
    case BTN_NEXT:
        if (!s_rightInv) {
            s_rightInv = true;
            display::redrawContent();
        }
        break;
    case BTN_PREV:
        if (!s_leftInv) {
            s_leftInv = true;
            display::redrawContent();
        }
        break;
    default:
        break;
    }
}

// Одиночное нажатие (контекст Task_Buttons)
void onClick(uint8_t index, void* ctx) {
    (void)ctx;
    if (s_screen != Screen::Menu) {
        return;  // пока открыта заглушка, кнопки меню игнорируются
    }
    switch (index) {
    case BTN_NEXT:
        s_rightInv = false;
        s_current = (s_current + 1) % MODE_COUNT;
        display::redrawContent();
        DBG("[MENU] mode -> %s\r\n", kModes[s_current].name);
        break;
    case BTN_PREV:
        s_leftInv = false;
        s_current = (s_current + MODE_COUNT - 1) % MODE_COUNT;
        display::redrawContent();
        DBG("[MENU] mode -> %s\r\n", kModes[s_current].name);
        break;
    case BTN_SELECT:
        s_screen = Screen::ModeStub;
        display::pushOverlay(renderModeStub);
        DBG("[MENU] mode stub: %s\r\n", kModes[s_current].name);
        break;
    default:
        break;
    }
}

// Удержание (контекст Task_Buttons)
void onHold(uint8_t index, void* ctx) {
    (void)ctx;
    if (s_screen != Screen::Menu) {
        if (index == BTN_SELECT) {  // долгое [*] - выход из заглушки
            s_screen = Screen::Menu;
            display::popOverlay();
            DBG("[MENU] stub closed\r\n");
        }
        return;
    }
    if (index == BTN_NEXT) {  // долгое [>] - меню общих настроек
        // Снять инверсию до открытия оверлея (FIFO: redrawContent
        // выполнится раньше pushOverlay, снимок оверлея - без инверсии)
        s_leftInv = false;
        s_rightInv = false;
        display::redrawContent();
        s_screen = Screen::SettingsStub;
        display::pushOverlay(renderSettingsStub);
        DBG("[MENU] settings stub\r\n");
    } else if (index == BTN_PREV) {  // долгое [<] - вернуть стрелку в норму
        if (s_leftInv) {
            s_leftInv = false;
            display::redrawContent();
        }
    }
}

}  // namespace

bool begin() {
    display::setContent(renderMenu);
    buttons::setPressHandler(onPress);
    buttons::setClickHandler(onClick);
    buttons::setHoldHandler(onHold);
    return true;
}

uint8_t currentIndex() {
    return s_current;
}

}  // namespace main_menu