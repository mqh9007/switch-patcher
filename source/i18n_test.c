// SPDX-License-Identifier: AGPL-3.0-only
#ifndef OPENPAK_HOST_TEST
#define OPENPAK_HOST_TEST
#endif
#include "i18n.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint64_t pack_code(const char *s) {
    uint64_t code = 0;
    for (int i = 0; i < 8 && s[i]; i++)
        code |= ((uint64_t)(unsigned char)s[i]) << (i * 8);
    return code;
}

// Strict UTF-8 validator: rejects stray continuation bytes, truncated sequences,
// overlong encodings, surrogates, and codepoints above U+10FFFF.
static bool valid_utf8(const char *s) {
    const unsigned char *p = (const unsigned char *)s;
    while (*p) {
        if (*p < 0x80) {
            p += 1;
        } else if ((*p & 0xe0) == 0xc0) {
            if ((p[1] & 0xc0) != 0x80) return false;
            unsigned cp = ((unsigned)(p[0] & 0x1f) << 6) | (p[1] & 0x3f);
            if (cp < 0x80) return false;
            p += 2;
        } else if ((*p & 0xf0) == 0xe0) {
            if ((p[1] & 0xc0) != 0x80 || (p[2] & 0xc0) != 0x80) return false;
            unsigned cp = ((unsigned)(p[0] & 0x0f) << 12) | ((unsigned)(p[1] & 0x3f) << 6) | (p[2] & 0x3f);
            if (cp < 0x800 || (cp >= 0xd800 && cp <= 0xdfff)) return false;
            p += 3;
        } else if ((*p & 0xf8) == 0xf0) {
            if ((p[1] & 0xc0) != 0x80 || (p[2] & 0xc0) != 0x80 || (p[3] & 0xc0) != 0x80) return false;
            unsigned cp = ((unsigned)(p[0] & 0x07) << 18) | ((unsigned)(p[1] & 0x3f) << 12) |
                          ((unsigned)(p[2] & 0x3f) << 6) | (p[3] & 0x3f);
            if (cp < 0x10000 || cp > 0x10ffff) return false;
            p += 4;
        } else {
            return false;
        }
    }
    return true;
}

// Extracts printf conversion specifiers (e.g. "%s|%d|%lld|") so every translation is
// verified to accept the exact same format argument types and order as English.
static void extract_fmt(const char *s, char *out, size_t cap) {
    size_t n = 0;
    for (const char *p = s; *p; p++) {
        if (*p != '%') continue;
        if (p[1] == '%') { p++; continue; }
        if (n + 1 < cap) out[n++] = '%';
        p++;
        while (*p && (strchr("-+ #0123456789.hljzt", *p) != NULL)) {
            if (n + 1 < cap) out[n++] = *p;
            p++;
        }
        if (*p && n + 1 < cap) out[n++] = *p;
        if (n + 1 < cap) out[n++] = '|';
        if (!*p) break;
    }
    out[n] = '\0';
}

int main(void) {
    // 1. All 18 Switch SetLanguage enum values + fallback
    assert(openpak_lang_from_set_language(0) == OPENPAK_LANG_JA);
    assert(openpak_lang_from_set_language(1) == OPENPAK_LANG_EN);
    assert(openpak_lang_from_set_language(2) == OPENPAK_LANG_FR);
    assert(openpak_lang_from_set_language(3) == OPENPAK_LANG_DE);
    assert(openpak_lang_from_set_language(4) == OPENPAK_LANG_IT);
    assert(openpak_lang_from_set_language(5) == OPENPAK_LANG_ES);
    assert(openpak_lang_from_set_language(6) == OPENPAK_LANG_ZH_HANS);
    assert(openpak_lang_from_set_language(7) == OPENPAK_LANG_KO);
    assert(openpak_lang_from_set_language(8) == OPENPAK_LANG_NL);
    assert(openpak_lang_from_set_language(9) == OPENPAK_LANG_PT);
    assert(openpak_lang_from_set_language(10) == OPENPAK_LANG_RU);
    assert(openpak_lang_from_set_language(11) == OPENPAK_LANG_ZH_HANT);
    assert(openpak_lang_from_set_language(12) == OPENPAK_LANG_EN);
    assert(openpak_lang_from_set_language(13) == OPENPAK_LANG_FR);
    assert(openpak_lang_from_set_language(14) == OPENPAK_LANG_ES);
    assert(openpak_lang_from_set_language(15) == OPENPAK_LANG_ZH_HANS);
    assert(openpak_lang_from_set_language(16) == OPENPAK_LANG_ZH_HANT);
    assert(openpak_lang_from_set_language(17) == OPENPAK_LANG_PT);
    assert(openpak_lang_from_set_language(-1) == OPENPAK_LANG_EN);
    assert(openpak_lang_from_set_language(18) == OPENPAK_LANG_EN);
    assert(openpak_lang_from_set_language(999) == OPENPAK_LANG_EN);

    // 2. All Switch BCP-47 u64 language codes + edge cases
    assert(openpak_lang_from_code(pack_code("ja")) == OPENPAK_LANG_JA);
    assert(openpak_lang_from_code(pack_code("en-US")) == OPENPAK_LANG_EN);
    assert(openpak_lang_from_code(pack_code("en-GB")) == OPENPAK_LANG_EN);
    assert(openpak_lang_from_code(pack_code("fr")) == OPENPAK_LANG_FR);
    assert(openpak_lang_from_code(pack_code("fr-CA")) == OPENPAK_LANG_FR);
    assert(openpak_lang_from_code(pack_code("de")) == OPENPAK_LANG_DE);
    assert(openpak_lang_from_code(pack_code("it")) == OPENPAK_LANG_IT);
    assert(openpak_lang_from_code(pack_code("es")) == OPENPAK_LANG_ES);
    assert(openpak_lang_from_code(pack_code("es-419")) == OPENPAK_LANG_ES);
    assert(openpak_lang_from_code(pack_code("zh-CN")) == OPENPAK_LANG_ZH_HANS);
    assert(openpak_lang_from_code(pack_code("zh-Hans")) == OPENPAK_LANG_ZH_HANS);
    assert(openpak_lang_from_code(pack_code("zh")) == OPENPAK_LANG_ZH_HANS);
    assert(openpak_lang_from_code(pack_code("zh-TW")) == OPENPAK_LANG_ZH_HANT);
    assert(openpak_lang_from_code(pack_code("zh-Hant")) == OPENPAK_LANG_ZH_HANT);
    assert(openpak_lang_from_code(pack_code("ZH-HANT")) == OPENPAK_LANG_ZH_HANT);
    assert(openpak_lang_from_code(pack_code("zh-HK")) == OPENPAK_LANG_ZH_HANT);
    assert(openpak_lang_from_code(pack_code("ko")) == OPENPAK_LANG_KO);
    assert(openpak_lang_from_code(pack_code("nl")) == OPENPAK_LANG_NL);
    assert(openpak_lang_from_code(pack_code("pt")) == OPENPAK_LANG_PT);
    assert(openpak_lang_from_code(pack_code("pt-BR")) == OPENPAK_LANG_PT);
    assert(openpak_lang_from_code(pack_code("ru")) == OPENPAK_LANG_RU);
    assert(openpak_lang_from_code(0) == OPENPAK_LANG_EN);
    assert(openpak_lang_from_code(pack_code("zz-ZZ")) == OPENPAK_LANG_EN);

    // 3. Completeness, valid UTF-8, and identical printf specifiers across all 12 locales
    for (int id = 0; id < STR_COUNT; id++) {
        const char *en = openpak_tr_for(OPENPAK_LANG_EN, (openpak_str_id)id);
        assert(en && en[0]);
        assert(valid_utf8(en));
        char en_fmt[64];
        extract_fmt(en, en_fmt, sizeof(en_fmt));

        for (int lang = 0; lang < OPENPAK_LANG_COUNT; lang++) {
            assert(openpak_tr_has((openpak_lang)lang, (openpak_str_id)id));
            const char *s = openpak_tr_for((openpak_lang)lang, (openpak_str_id)id);
            assert(s && s[0]);
            if (!valid_utf8(s)) {
                fprintf(stderr, "Invalid UTF-8 in lang=%s id=%d: %s\n",
                        openpak_i18n_lang_tag((openpak_lang)lang), id, s);
                return 1;
            }
            char fmt[64];
            extract_fmt(s, fmt, sizeof(fmt));
            if (strcmp(en_fmt, fmt) != 0) {
                fprintf(stderr, "Format mismatch in lang=%s id=%d: en='%s' got='%s'\n",
                        openpak_i18n_lang_tag((openpak_lang)lang), id, en_fmt, fmt);
                return 1;
            }
        }
    }

    // 4. Active language switching, tags, and bounds safety
    openpak_i18n_init();
    assert(openpak_i18n_lang() == OPENPAK_LANG_EN);
    assert(strcmp(openpak_tr(STR_NETWORK_SELECTOR), "Network selector") == 0);
    assert(strcmp(openpak_tr(STR_COUNT), "") == 0);

    openpak_i18n_set(OPENPAK_LANG_JA);
    assert(openpak_i18n_lang() == OPENPAK_LANG_JA);
    assert(strcmp(openpak_i18n_lang_tag(OPENPAK_LANG_JA), "ja") == 0);
    assert(strcmp(openpak_tr(STR_NETWORK_SELECTOR), "ネットワーク選択") == 0);

    openpak_i18n_set(OPENPAK_LANG_COUNT);
    assert(openpak_i18n_lang() == OPENPAK_LANG_EN);

    puts("i18n tests passed");
    return 0;
}
