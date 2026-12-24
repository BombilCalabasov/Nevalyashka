/*
 * Главное меню выбора режима работы (см. main_menu.h, docs/UI_logic.md).
 *
 * Рендер основного окна выполняется в Task_Display через display::setContent():
 * иконка режима 40x40 (icons.h), подпись шрифтом 5x8, стрелки 15x30
 * (u8g2_font_open_iconic_arrow_4x_t: 0x4E - "<", 0x4D - ">").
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

// Геометрия: иконка 40x40 в зоне y16..55, подпись 5x8 (базовая 62),
// стрелки 15x30 по краям (базовая 51).
constexpr int16_t ICON_W = 40;
constexpr int16_t ICON_H = 40;
constexpr int16_t ICON_X = (display::WIDTH - ICON_W) / 2;  // 44
constexpr int16_t ICON_Y = display::HEADER_H;              // 16
constexpr int16_t ARROW_BASE_Y = 51;
constexpr int16_t ARROW_LEFT_X = 2;
constexpr int16_t ARROW_RIGHT_X = display::WIDTH - 15 - 2;  // 111
constexpr int16_t LABEL_BASE_Y = 62;

// Коды глифов open_iconic_arrow_4x (сплошные треугольники)
constexpr uint16_t GLYPH_ARROW_LEFT = 0x4E;   // <
constexpr uint16_t GLYPH_ARROW_RIGHT = 0x4D;  // >

// Рендерер главного меню (вызывается из Task_Display)
void renderMenu(U8G2& g, void* ctx) {
    (void)ctx;
    const Mode& mode = kModes[s_current];

    // Иконка режима: 0-биты = тёмный контур на тёмном фоне (invert=true рисует 0-биты),
    // MSB=left (меню-иконки 40x40 используют MSB-first формат)
    icons::drawXbm(g, ICON_X, ICON_Y, mode.bitmap, ICON_W, ICON_H, true, true);

    // Стрелки по краям экрана
    g.setFont(u8g2_font_open_iconic_arrow_4x_t);
    g.drawGlyph(ARROW_LEFT_X, ARROW_BASE_Y, GLYPH_ARROW_LEFT);
    g.drawGlyph(ARROW_RIGHT_X, ARROW_BASE_Y, GLYPH_ARROW_RIGHT);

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

// Одиночное нажатие (контекст Task_Buttons)
void onClick(uint8_t index, void* ctx) {
    (void)ctx;
    if (s_screen != Screen::Menu) {
        return;  // пока открыта заглушка, кнопки меню игнорируются
    }
    switch (index) {
    case BTN_NEXT:
        s_current = (s_current + 1) % MODE_COUNT;
        display::redrawContent();
        DBG("[MENU] mode -> %s\r\n", kModes[s_current].name);
        break;
    case BTN_PREV:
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
        s_screen = Screen::SettingsStub;
        display::pushOverlay(renderSettingsStub);
        DBG("[MENU] settings stub\r\n");
    }
}

}  // namespace

bool begin() {
    display::setContent(renderMenu);
    buttons::setClickHandler(onClick);
    buttons::setHoldHandler(onHold);
    return true;
}

uint8_t currentIndex() {
    return s_current;
}

}  // namespace main_menu