#include "text.h"
#include "i18n.h"

#include <ft2build.h>
#include FT_FREETYPE_H

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static FT_Library lib;
static FT_Face faces[PlSharedFontType_Total];
static int face_px[PlSharedFontType_Total];
static int nfaces;
static bool ready;

static void add_font(const PlFontData *fd) {
    if (!fd || !fd->address || !fd->size || nfaces >= PlSharedFontType_Total) return;
    FT_Face f = NULL;
    if (FT_New_Memory_Face(lib, (const FT_Byte *)fd->address, (FT_Long)fd->size, 0, &f) == 0) {
        faces[nfaces] = f;
        face_px[nfaces] = 0;
        nfaces++;
    }
}

bool txt_init(void) {
    if (FT_Init_FreeType(&lib)) return false;
    nfaces = 0;

    // Ask pl:u for the ordered shared-font fallback stack matching the console's LanguageCode
    // so Simplified/Traditional Chinese, Korean, Japanese, Cyrillic and Latin all use the
    // right regional glyph set.
    u64 lang_code = openpak_i18n_language_code();
    if (lang_code) {
        PlFontData list[PlSharedFontType_Total];
        s32 total = 0;
        if (R_SUCCEEDED(plGetSharedFont(lang_code, list, PlSharedFontType_Total, &total))) {
            if (total > PlSharedFontType_Total) total = PlSharedFontType_Total;
            for (s32 i = 0; i < total; i++) add_font(&list[i]);
        }
    }

    if (nfaces == 0) {
        PlFontData fd;
        if (R_SUCCEEDED(plGetSharedFontByType(&fd, PlSharedFontType_Standard)))
            add_font(&fd);
    }

    if (nfaces == 0) {
        FT_Done_FreeType(lib);
        return false;
    }
    ready = true;
    return true;
}

void txt_exit(void) {
    if (!ready) return;
    for (int i = 0; i < nfaces; i++) {
        FT_Done_Face(faces[i]);
        faces[i] = NULL;
        face_px[i] = 0;
    }
    nfaces = 0;
    FT_Done_FreeType(lib);
    ready = false;
}

static void use_size(int idx, int px) {
    if (px != face_px[idx]) {
        FT_Set_Pixel_Sizes(faces[idx], 0, (FT_UInt)px);
        face_px[idx] = px;
    }
}

static FT_Face pick_face(u32 cp, int px, FT_UInt *out_gid) {
    for (int i = 0; i < nfaces; i++) {
        FT_UInt gid = FT_Get_Char_Index(faces[i], cp);
        if (gid) {
            use_size(i, px);
            *out_gid = gid;
            return faces[i];
        }
    }
    use_size(0, px);
    *out_gid = 0;
    return faces[0];
}

int txt_line_height(int px) { return px * 5 / 4; }

// Full 1-4 byte UTF-8 decoder with continuation-byte checks so truncated or invalid bytes
// degrade safely without reading past NUL.
static const char *next_cp(const char *s, u32 *cp) {
    u8 c = (u8)s[0];
    if (c < 0x80) {
        *cp = c;
        return s + 1;
    }
    if ((c & 0xe0) == 0xc0 && ((u8)s[1] & 0xc0) == 0x80) {
        *cp = ((u32)(c & 0x1f) << 6) | ((u8)s[1] & 0x3f);
        return s + 2;
    }
    if ((c & 0xf0) == 0xe0 && ((u8)s[1] & 0xc0) == 0x80 && ((u8)s[2] & 0xc0) == 0x80) {
        *cp = ((u32)(c & 0x0f) << 12) | (((u8)s[1] & 0x3f) << 6) | ((u8)s[2] & 0x3f);
        return s + 3;
    }
    if ((c & 0xf8) == 0xf0 && ((u8)s[1] & 0xc0) == 0x80 && ((u8)s[2] & 0xc0) == 0x80 &&
        ((u8)s[3] & 0xc0) == 0x80) {
        *cp = ((u32)(c & 0x07) << 18) | (((u8)s[1] & 0x3f) << 12) | (((u8)s[2] & 0x3f) << 6) |
              ((u8)s[3] & 0x3f);
        return s + 4;
    }
    *cp = c;
    return s + 1;
}

static int measure(int px, const char *text) {
    if (!ready) return 0;
    int w = 0;
    for (const char *p = text; *p;) {
        u32 cp;
        p = next_cp(p, &cp);
        FT_UInt gid = 0;
        FT_Face face = pick_face(cp, px, &gid);
        if (FT_Load_Glyph(face, gid, FT_LOAD_DEFAULT)) continue;
        w += (int)(face->glyph->advance.x >> 6);
    }
    return w;
}

static int render(int x, int y, int px, Color c, const char *text) {
    if (!ready) return 0;
    int pen = x;
    int baseline = y + px;   // y is the top of the line
    for (const char *p = text; *p;) {
        u32 cp;
        p = next_cp(p, &cp);
        FT_UInt gid = 0;
        FT_Face face = pick_face(cp, px, &gid);
        if (FT_Load_Glyph(face, gid, FT_LOAD_RENDER)) continue;
        FT_GlyphSlot g = face->glyph;
        for (unsigned row = 0; row < g->bitmap.rows; row++) {
            for (unsigned col = 0; col < g->bitmap.width; col++) {
                u8 cov = g->bitmap.buffer[row * g->bitmap.pitch + col];
                if (!cov) continue;
                Color px_c = {c.r, c.g, c.b, (u8)((cov * c.a) / 255)};
                gfx_pixel(pen + g->bitmap_left + (int)col, baseline - g->bitmap_top + (int)row, px_c);
            }
        }
        pen += (int)(g->advance.x >> 6);
    }
    return pen - x;
}

int txt_width(int px, const char *fmt, ...) {
    char line[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    return measure(px, line);
}

int txt_draw(int x, int y, int px, txt_align a, Color c, const char *fmt, ...) {
    char line[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);

    if (a == TXT_CENTER) x -= measure(px, line) / 2;
    else if (a == TXT_RIGHT) x -= measure(px, line);
    return render(x, y, px, c, line);
}

int txt_draw_fit(int x, int y, int px, int max_w, txt_align a, Color c, const char *fmt, ...) {
    char line[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);

    int use_px = px;
    int w = measure(use_px, line);
    while (max_w > 0 && w > max_w && use_px > 14) {
        use_px--;
        w = measure(use_px, line);
    }
    int draw_y = y + (px - use_px) / 2;
    if (a == TXT_CENTER) x -= w / 2;
    else if (a == TXT_RIGHT) x -= w;
    return render(x, draw_y, use_px, c, line);
}
