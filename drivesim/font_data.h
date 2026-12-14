#ifndef FONT_DATA_H
#define FONT_DATA_H
/* Several pre-rendered sizes of the same font (see tools/gen_font.py). Glyphs 32..127, index 95 is '?', 96..111 are Spanish accented letters. */
#define FONT_COUNT 4
typedef struct {
    int size;                   /* font pixel size the atlas was rendered at */
    int cw, ch, cols, base;     /* cell width/height, columns, baseline offset */
    int tw, th;                 /* atlas texture size (power of two) */
    const unsigned char *adv;   /* 112 advances in pixels */
    const unsigned char *atlas; /* tw*th 8-bit alpha */
} FontDef;
extern const FontDef g_fonts[FONT_COUNT];
#endif
