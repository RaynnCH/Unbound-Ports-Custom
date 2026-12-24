// Lora text for the Journal panel in hud_journal.c.
#include "soh/ModApi/ModApi.h"
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "functions.h"
#include "macros.h"
#include "variables.h"
#include "z_kaleido_tabfont.h"

typedef struct {
    uint8_t r, g, b, a;
} Rgba;

/* Lora atlas text, ported from 933 KaleidoScope_Font* (same scale
 * semantics: 100 = 4 texels per screen unit, ~9 units font height;
 * horizontal positions in quarters of a unit). Drawn on OVERLAY_DISP,
 * where this module's chrome lives, instead of 933's POLY_OPA_DISP, so
 * labels stay above the tab-bar rects. */
static uint8_t sTabFontTex[TABFONT_TEXEL_COUNT] __attribute__((aligned(16)));
static bool sTabFontReady = false;

static void FontInit(void) {
    if (sTabFontReady) {
        return;
    }
    for (int32_t i = 0; i < TABFONT_TEXEL_COUNT / 2; i++) {
        sTabFontTex[i * 2] = (uint8_t)(0xF0 | (sTabFontPacked[i] >> 4));
        sTabFontTex[i * 2 + 1] = (uint8_t)(0xF0 | (sTabFontPacked[i] & 0x0F));
    }
    sTabFontReady = true;
}
static const TabFontGlyph* FontFindGlyph(uint32_t cp) {
    int32_t lo = 0;
    int32_t hi = TABFONT_GLYPH_COUNT - 1;
    while (lo <= hi) {
        int32_t mid = (lo + hi) / 2;
        if (sTabFontGlyphs[mid].cp == cp) {
            return &sTabFontGlyphs[mid];
        }
        if (sTabFontGlyphs[mid].cp < cp) {
            lo = mid + 1;
        } else {
            hi = mid - 1;
        }
    }
    return NULL;
}
static uint32_t FontNextCp(const char** p, const char* end) {
    const uint8_t* str;
    uint32_t c;
    if (p == NULL || *p == NULL || *p >= end) {
        return '?';
    }
    str = (const uint8_t*)*p;
    c = str[0];
    if (c < 0x80) {
        *p += 1;
        return c;
    }
    if ((c & 0xE0) == 0xC0 && (*p + 1) < end && (str[1] & 0xC0) == 0x80) {
        *p += 2;
        return ((c & 0x1F) << 6) | (str[1] & 0x3F);
    }
    *p += 1;
    return '?';
}
/* Width in quarters of a screen unit (len < 0 = whole string). */
static int32_t FontWidthQ(const char* text, int32_t len, int32_t sc) {
    const char* p;
    const char* end;
    int32_t w = 0;
    if (text == NULL || len == 0 || sc <= 0) {
        return 0;
    }
    p = text;
    end = text + (len < 0 ? (int32_t)strlen(text) : len);
    while (p < end) {
        const TabFontGlyph* g = FontFindGlyph(FontNextCp(&p, end));
        if (g == NULL) {
            g = FontFindGlyph('?');
        }
        if (g != NULL) {
            w += (g->adv * sc + 50) / 100;
        }
    }
    return w;
}
static void FontDrawQ(PlayState* play, const char* text, int32_t xq, int32_t y, int32_t sc, Rgba c) {
    const char* p;
    const char* end;
    if (text == NULL || sc <= 0 || c.a == 0) {
        return;
    }
    p = text;
    end = text + strlen(text);
    FontInit();
    OPEN_DISPS(play->state.gfxCtx);
    gDPPipeSync(OVERLAY_DISP++);
    gDPSetCombineLERP(OVERLAY_DISP++, TEXEL0, 0, PRIMITIVE, 0, TEXEL0, 0, PRIMITIVE, 0, TEXEL0, 0, PRIMITIVE, 0,
                      TEXEL0, 0, PRIMITIVE, 0);
    gDPSetTextureFilter(OVERLAY_DISP++, G_TF_BILERP);
    gDPSetPrimColor(OVERLAY_DISP++, 0, 0, c.r, c.g, c.b, c.a);
    while (p < end) {
        uint32_t cp = FontNextCp(&p, end);
        const TabFontGlyph* gl = FontFindGlyph(cp);
        if (gl == NULL) {
            gl = FontFindGlyph('?');
        }
        if (gl == NULL) {
            continue;
        }
        if (cp != ' ' && gl->cw > 0 && gl->off + (uint32_t)gl->cw * TABFONT_GH <= TABFONT_TEXEL_COUNT) {
            int32_t ulx = xq - (TABFONT_PAD * sc) / 100;
            int32_t uly = y * 4;
            int32_t lrx = ulx + (gl->cw * sc) / 100;
            int32_t lry = uly + (TABFONT_GH * sc) / 100;
            gDPLoadTextureBlock(OVERLAY_DISP++, &sTabFontTex[gl->off], G_IM_FMT_IA, G_IM_SIZ_8b, gl->cw, TABFONT_GH,
                                0, G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMASK, G_TX_NOMASK,
                                G_TX_NOLOD, G_TX_NOLOD);
            gSPWideTextureRectangle(OVERLAY_DISP++, ulx, uly, lrx, lry, G_TX_RENDERTILE, 0, 0, (4 << 10) * 100 / sc,
                                    (4 << 10) * 100 / sc);
        }
        xq += (gl->adv * sc + 50) / 100;
    }
    /* Restore the fill combiner so later rects are not glyph-modulated. */
    gDPPipeSync(OVERLAY_DISP++);
    gDPSetCombineMode(OVERLAY_DISP++, G_CC_PRIMITIVE, G_CC_PRIMITIVE);
    gDPPipeSync(OVERLAY_DISP++);
    CLOSE_DISPS(play->state.gfxCtx);
}
void RedemakePause_Text(PlayState* play, const char* str, int x, int y, int sc, uint32_t rgba) {
    FontDrawQ(play, str, x * 4, y, sc,
              (Rgba){ (uint8_t)(rgba >> 24), (uint8_t)(rgba >> 16), (uint8_t)(rgba >> 8), (uint8_t)rgba });
}
void RedemakePause_Wrapped(PlayState* play, const char* str, int x, int y, int width, int sc, uint32_t rgba) {
    Rgba c = { (uint8_t)(rgba >> 24), (uint8_t)(rgba >> 16), (uint8_t)(rgba >> 8), (uint8_t)rgba };
    const char* p = str;
    char line[128];
    for (int n = 0; n < 9 && *p != '\0'; n++) {
        const char* end = p;
        const char* fit = NULL;
        while (*end != '\0') {
            const char* next = end;
            while (*next == ' ') next++;
            while (*next != '\0' && *next != ' ') next++;
            if (FontWidthQ(p, (int32_t)(next - p), sc) > width * 4 && fit != NULL) break;
            fit = next;
            end = next;
        }
        size_t len = (size_t)((fit != NULL ? fit : end) - p);
        if (len >= sizeof(line)) len = sizeof(line) - 1;
        memcpy(line, p, len);
        line[len] = '\0';
        FontDrawQ(play, line, x * 4, y + n * 10, sc, c);
        p = fit != NULL ? fit : end;
        while (*p == ' ') p++;
    }
}
