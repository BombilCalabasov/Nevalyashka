Проанализировал страницу image2cpp и текущий формат данных в проекте. Вот оптимальные настройки:

## Рекомендуемые параметры для image2cpp:

### Шаг 2: Image Settings
- **Canvas background color:** `White` (белый фон — как в ваших BMP-файлах)
- **Invert image colors:** `☐` (выключено — не инвертировать)
- **Dithering mode:** `None` (без дизеринга)
- **Rotate image:** `0°` (без поворота)
- **Flip image:** `☐ horizontally` / `☐ vertically` (без отражения)

### Шаг 3: Output
- **Draw mode:** `Horizontal (0)` или `Monochrome (1)` — оба дают row-major, но лучше `Monochrome` для 1 bpp
- **Code output format:** `Arduino code` (с комментариями)
- **Extra formatting options:**
  - `☑ Add comments to code output` (добавить комментарии)
  - `☑ Swap bits in bytes MSB -> LSB` — **ВАЖНО: включить этот параметр!**
  - **Byte prefix:** `0x`
  - **Separator between bytes:** `, ` (запятая с пробелом)
  - **Bytes per row:** `0` (автоматически по ширине изображения)
  - `☐ Ascii preview` (опционально, для отладки)

## Почему именно так:

1. **Swap bits MSB -> LSB** — это ключевой параметр! Сейчас ваши 40×40 иконки закодированы в MSB-first формате, а 16×16 — в LSB-first. Если включить этот параметр, **все новые иконки будут в LSB-first** (как 16×16), и можно будет убрать параметр `msbFirst` из `drawXbm()`, упростив код.

2. **White background + без инверсии** — соответствует текущему формату: 1 = белый фон, 0 = чёрный контур.

3. **Monochrome mode** — даёт компактный row-major формат, совместимый с `drawXbm()`.

## Альтернатива: конвертировать в LSB-first

Если включите **Swap bits MSB -> LSB**, все новые иконки будут в LSB-first (как `icon_SD`). Тогда можно:
- Убрать параметр `msbFirst` из `drawXbm()` 
- Использовать `drawXbm(..., invert=true)` без последнего параметра для всех иконок
- Конвертировать существующие 40×40 иконки заново в LSB-first

Хотите, чтобы я подготовил план миграции на LSB-first формат для всех иконок?