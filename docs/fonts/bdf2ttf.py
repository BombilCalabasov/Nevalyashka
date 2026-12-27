#!/usr/bin/env python3
"""
Генератор TTF из BDF-файла open_iconic_all U8g2.
Назначает иконкам PUA-коды U+E000+.

Использование:
    python bdf2ttf.py                          # скачает BDF с GitHub
    python bdf2ttf.py open_iconic_all_2x.bdf   # локальный файл
    python bdf2ttf.py open_iconic_all_2x.bdf my_icons.ttf
"""

import re
import os
import sys
import urllib.request
from fontTools.fontBuilder import FontBuilder
from fontTools.pens.ttGlyphPen import TTGlyphPen

BDF_URL = "https://raw.githubusercontent.com/olikraus/u8g2/master/tools/font/bdf/open_iconic_all_2x.bdf"
UPM = 1024          # единиц на em (стандарт для пиксельных шрифтов — кратное 16)
PUA_START = 0xE000  # начало Private Use Area


def download_bdf(path):
    print(f"Скачиваю {BDF_URL} ...")
    urllib.request.urlretrieve(BDF_URL, path)
    print(f"Сохранено: {path}")


def parse_bdf(path):
    """Парсит BDF и возвращает список глифов в порядке следования."""
    with open(path, "r", encoding="utf-8", errors="ignore") as f:
        content = f.read()

    pattern = re.compile(
        r"STARTCHAR\s+(.+?)\s+"
        r"ENCODING\s+(\d+)\s+"
        r"DWIDTH\s+\d+\s+\d+\s+"
        r"BBX\s+(\d+)\s+(\d+)\s+(-?\d+)\s+(-?\d+)\s+"
        r"BITMAP\s+((?:[0-9A-Fa-f]+\s*)+)\s+"
        r"ENDCHAR",
        re.DOTALL,
    )

    glyphs = []
    for m in pattern.finditer(content):
        raw_name = m.group(1).strip()
        encoding = int(m.group(2))
        bbx_w, bbx_h = int(m.group(3)), int(m.group(4))
        bbx_x, bbx_y = int(m.group(5)), int(m.group(6))
        hex_rows = m.group(7).split()

        # Собираем битмап: список строк, каждая — список битов (0/1)
        rows = []
        for h in hex_rows:
            val = int(h, 16)
            # 4 hex-символа = 16 бит
            bits = [(val >> (15 - i)) & 1 for i in range(16)]
            rows.append(bits)

        # Очищаем имя: убираем путь и расширение
        clean = raw_name.split("/")[-1]
        clean = re.sub(r"\.(png|svg)$", "", clean)
        clean = re.sub(r"[^A-Za-z0-9_]", "_", clean)
        if not clean:
            clean = f"glyph_{encoding}"

        glyphs.append({
            "name": clean,
            "encoding": encoding,
            "width": bbx_w,
            "height": bbx_h,
            "x": bbx_x,
            "y": bbx_y,
            "rows": rows,
        })

    return glyphs

def build_ttf(glyphs, output_path):
    glyph_order = [".notdef"]
    char_map = {}
    seen_names = set()

    for i, g in enumerate(glyphs):
        name = g["name"]
        base = name
        suffix = 0
        while name in seen_names:
            suffix += 1
            name = f"{base}_{suffix}"
        seen_names.add(name)
        glyph_order.append(name)
        char_map[PUA_START + i] = name

    fb = FontBuilder(UPM, isTTF=True)
    fb.setupGlyphOrder(glyph_order)
    fb.setupCharacterMap(char_map)

    glyph_set = {}
    h_metrics = {}

    pen = TTGlyphPen(None)
    glyph_set[".notdef"] = pen.glyph()
    h_metrics[".notdef"] = (UPM // 2, 0)

    # Масштаб и отступы
    scale = UPM / 18  # чуть меньше, чтобы был padding
    padding = UPM // 18  # отступ снизу

    for g in glyphs:
        pen = TTGlyphPen(None)
        rows = g["rows"]
        rows_count = len(rows)

        for y_idx, row in enumerate(rows):
            for x_idx, bit in enumerate(row):
                if not bit:
                    continue
                x0 = g["x"] * scale + x_idx * scale
                # Рисуем от baseline вверх с padding
                y_bottom = padding + y_idx * scale
                y_top = y_bottom + scale

                pen.moveTo((x0, y_bottom))
                pen.lineTo((x0 + scale, y_bottom))
                pen.lineTo((x0 + scale, y_top))
                pen.lineTo((x0, y_top))
                pen.closePath()

        glyph_set[g["name"]] = pen.glyph()
        width = max(int(g["width"] * scale), UPM // 4)
        h_metrics[g["name"]] = (width, 0)

    fb.setupGlyf(glyph_set)
    fb.setupHorizontalMetrics(h_metrics)
    fb.setupHorizontalHeader(ascent=UPM, descent=0)

    fb.setupNameTable({
        "familyName": "OpenIconicAll",
        "styleName": "Regular",
    })
    fb.setupOS2()
    fb.setupPost()
    fb.setupHead(unitsPerEm=UPM)

    fb.font.save(output_path)
    print(f"\n✓ Сохранено: {output_path}")
    print(f"  Глифов: {len(glyphs)}")
    print(f"  PUA диапазон: U+{PUA_START:04X} – U+{PUA_START + len(glyphs) - 1:04X}")

def main():
    bdf_path = sys.argv[1] if len(sys.argv) > 1 else "open_iconic_all_2x.bdf"
    out_path = sys.argv[2] if len(sys.argv) > 2 else "open_iconic_all.ttf"

    if not os.path.exists(bdf_path):
        if len(sys.argv) == 1:
            download_bdf(bdf_path)
        else:
            print(f"Файл не найден: {bdf_path}")
            sys.exit(1)

    print(f"Читаю {bdf_path} ...")
    glyphs = parse_bdf(bdf_path)
    if not glyphs:
        print("Глифы не найдены!")
        sys.exit(1)

    print(f"Найдено глифов: {len(glyphs)}")
    build_ttf(glyphs, out_path)


if __name__ == "__main__":
    main()