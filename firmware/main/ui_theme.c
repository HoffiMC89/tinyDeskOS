#include "ui_theme.h"
#include "owner_config.h"
#include "demo.h"
#include "esp_err.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

lv_color_t g_pal[P_COUNT];
static bool s_light;

// Look 0, with every colour spelled out, comes from the config file.
static const uint32_t DARK[P_COUNT] = OWN_LOOK_DARK;
static const uint32_t LIGHT[P_COUNT] = OWN_LOOK_LIGHT;

// The other looks are built from a few seed colours each; the rest of the palette is mixed from them
// so that every token exists in every look. Status colours (good, warn, bad) are the same everywhere.
typedef struct { uint32_t bg, panel, ink, muted, line, brand, accent, blue; } seed_t;
static const struct { const char *name; int radius; seed_t light, dark; } LOOK[UI_LOOKS] = {
    { OWN_LOOK_NAME, OWN_LOOK_RADIUS, { 0 }, { 0 } },   // its two palettes are the tables above
    { "Slate",  14, { 0xF3F4F6, 0xFFFFFF, 0x111827, 0x5B6472, 0xE2E5EA, 0x2563EB, 0x1F2937, 0x4D78E5 },
                    { 0x0B0F14, 0x131922, 0xF1F5F9, 0x9AA6B5, 0x263040, 0x7DB0FF, 0xE2E8F0, 0x4D78E5 } },
    { "Forest", 24, { 0xF2F6F1, 0xFFFFFF, 0x1B2A22, 0x5A6B60, 0xDAE4DB, 0x2F7D4F, 0xC2691A, 0x3F7FB5 },
                    { 0x0B130F, 0x122019, 0xEEF5EF, 0x9DB0A3, 0x223529, 0x6FD39A, 0xF0B060, 0x5E9BD0 } },
    { "Ocean",  28, { 0xEEF6F8, 0xFFFFFF, 0x0F2A33, 0x526D77, 0xD3E3E8, 0x0C8497, 0xE2573F, 0x3D6FD8 },
                    { 0x061217, 0x0C1E26, 0xEAF6F9, 0x93AEB8, 0x1B3540, 0x4FD1E0, 0xFF8A75, 0x5B8CF0 } },
    { "Sand",   18, { 0xF5EFE5, 0xFFFCF6, 0x2E2A24, 0x71685B, 0xE4D9C7, 0xA44C27, 0x2A6A65, 0x4A6FA5 },
                    { 0x15120E, 0x1F1B15, 0xF5EFE4, 0xB3A796, 0x352E24, 0xE59A6E, 0x6CC5BD, 0x7E9FD0 } },
    { "Mono",    6, { 0xFFFFFF, 0xFFFFFF, 0x000000, 0x4A4A4A, 0xBDBDBD, 0x111111, 0xD92D20, 0x333333 },
                    { 0x000000, 0x0C0C0C, 0xFFFFFF, 0xB0B0B0, 0x3A3A3A, 0xF2F2F2, 0xFF5A4D, 0x8A8A8A } },
};
int g_radius = OWN_LOOK_RADIUS;
static int s_look;

static uint32_t mix(uint32_t a, uint32_t b, int pct_a)   // pct_a percent of a, the rest b
{
    uint32_t out = 0;
    for (int sh = 0; sh <= 16; sh += 8) out |= ((((a >> sh) & 255) * pct_a + ((b >> sh) & 255) * (100 - pct_a) + 50) / 100) << sh;
    return out;
}

uint32_t ui_look_colour(int look, bool light, int token)
{
    const uint32_t *base = light ? LIGHT : DARK;
    if (look <= 0 || look >= UI_LOOKS) return base[token];
    const seed_t *k = light ? &LOOK[look].light : &LOOK[look].dark;
    switch (token) {
    case P_BG:         return k->bg;
    case P_BG_2:       return mix(k->bg, k->ink, 96);
    case P_PANEL:      return k->panel;
    case P_PANEL_HI:   return mix(k->panel, k->ink, 93);
    case P_INK:        return k->ink;
    case P_MUTED:      return k->muted;
    case P_FAINT:      return mix(k->muted, k->panel, 62);
    case P_LINE:       return k->line;
    case P_HAIR:       return mix(k->line, k->panel, 70);
    case P_BRAND:      return k->brand;
    case P_BRAND_DEEP: return k->brand;
    case P_BRAND_SOFT: return mix(k->brand, k->panel, 14);
    case P_BLUE:       return k->blue;
    case P_BLUE_FG:    return light ? mix(k->blue, k->ink, 75) : mix(k->blue, 0xFFFFFF, 60);
    case P_BLUE_SOFT:  return mix(k->blue, k->panel, 14);
    case P_WARM:       return k->accent;
    case P_WARM_SOFT:  return mix(k->accent, k->panel, 15);
    case P_HERO:       return mix(k->brand, light ? k->panel : k->bg, 11);
    case P_HERO_LINE:  return mix(k->brand, k->panel, 26);
    case P_TOAST:      return light ? k->panel : mix(k->panel, k->ink, 93);
    case P_TOAST_HI:   return light ? k->bg : mix(k->panel, k->ink, 88);
    case P_ON_ACCENT:  return light ? 0xFFFFFF : k->bg;
    default:           return base[token];
    }
}

const char *ui_look_name(int look) { return look == 0 && demo_on() ? "Classic" : look >= 0 && look < UI_LOOKS ? LOOK[look].name : ""; }   // the owner's theme name stays private in demo mode
int ui_look_radius(int look) { return look >= 0 && look < UI_LOOKS ? LOOK[look].radius : OWN_LOOK_RADIUS; }

void ui_theme_set(bool light)
{
    extern int settings_get_int(const char *key, int def);
    s_light = light;
    s_look = settings_get_int("look", 0);
    if (s_look < 0 || s_look >= UI_LOOKS) s_look = 0;
    g_radius = LOOK[s_look].radius;
    for (int i = 0; i < P_COUNT; i++) g_pal[i] = lv_color_hex(ui_look_colour(s_look, light, i));
}

void ui_look_apply(void) { ui_theme_set(s_light); }

// The owner's logo arrives as text: its width in "logo_w" and one hex digit of opacity per pixel,
// row by row, in "logo_a" then "logo_b" (one setting holds at most 4,000 characters).
volatile bool g_look_dirty;
static uint8_t *s_logo_map;
static lv_image_dsc_t s_logo_dsc;

void ui_logo_reload(void)
{
    extern int settings_get_int(const char *key, int def);
    extern esp_err_t settings_get_str(const char *key, char *out, size_t len, const char *def);
    uint8_t *old = s_logo_map;
    s_logo_map = NULL;
    free(old);
    int w = settings_get_int("logo_w", 0), need = w * UI_LOGO_H;
    if (w < 4 || w > UI_LOGO_W_MAX) return;
    char *hex = malloc(2 * 3700);
    uint8_t *map = malloc(need);
    if (hex && map) {
        settings_get_str("logo_a", hex, 3700, "");
        int n = strlen(hex);
        settings_get_str("logo_b", hex + n, 3700, "");
        bool ok = (int)strlen(hex) == need;
        for (int i = 0; ok && i < need; i++) {
            char ch = hex[i];
            int v = ch >= '0' && ch <= '9' ? ch - '0' : ch >= 'a' && ch <= 'f' ? ch - 'a' + 10 : -1;
            if (v < 0) ok = false; else map[i] = v * 17;
        }
        if (ok) {
            s_logo_dsc = (lv_image_dsc_t){ .header = { .magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_A8, .w = w, .h = UI_LOGO_H, .stride = w },
                                           .data_size = need, .data = map };
            s_logo_map = map;
            map = NULL;
        }
    }
    free(hex);
    free(map);
}

bool ui_logo_is_own(void) { return s_logo_map != NULL; }
const lv_image_dsc_t *ui_logo(void) { return s_logo_map ? &s_logo_dsc : &img_logo_30; }

bool ui_theme_is_light(void) { return s_light; }

const char *ui_wx_icon(int cond, bool night)
{
    switch (cond) {
    case 0: return night ? IC_MOON : IC_SUN;
    case 1: return night ? IC_CLOUD_MOON : IC_CLOUD_SUN;
    case 2: return IC_CLOUD;
    case 3: return IC_CLOUD_RAIN;
    case 4: return IC_CLOUD_LIGHTNING;
    case 5: return IC_CLOUD_SNOW;
    default: return IC_CLOUD_FOG;
    }
}

lv_color_t ui_wx_color(int cond, bool night)
{
    if (cond <= 1) return night ? T_BRAND : T_WARM;
    return cond == 3 || cond == 5 ? T_BLUE_FG : cond == 4 ? T_WARN : T_MUTED;
}

lv_obj_t *ui_box(lv_obj_t *parent, lv_flex_flow_t flow, int gap)
{
    lv_obj_t *b = lv_obj_create(parent);
    lv_obj_remove_style_all(b);
    lv_obj_set_style_pad_gap(b, gap, 0);
    lv_obj_set_flex_flow(b, flow);
    lv_obj_set_size(b, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_remove_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(b, LV_OBJ_FLAG_EVENT_BUBBLE);
    return b;
}

lv_obj_t *ui_text(lv_obj_t *parent, const lv_font_t *font, lv_color_t color, const char *s)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    lv_label_set_text(l, s);
    lv_obj_add_flag(l, LV_OBJ_FLAG_EVENT_BUBBLE);
    return l;
}

lv_obj_t *ui_wrap(lv_obj_t *parent, const lv_font_t *font, lv_color_t color, const char *s)
{
    lv_obj_t *l = ui_text(parent, font, color, s);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_width(l, lv_pct(100));
    return l;
}

lv_obj_t *ui_eyebrow(lv_obj_t *parent, lv_color_t color, const char *s)
{
    char up[64];
    size_t i = 0;
    for (; s[i] && i < sizeof(up) - 1; i++) up[i] = (char)toupper((unsigned char)s[i]);
    up[i] = 0;
    lv_obj_t *l = ui_text(parent, &font_mono_13, color, up);
    lv_obj_set_style_text_letter_space(l, 2, 0);
    return l;
}

lv_obj_t *ui_card(lv_obj_t *parent)
{
    lv_obj_t *c = lv_obj_create(parent);
    lv_obj_remove_style_all(c);
    lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(c, T_PANEL, 0);
    lv_obj_set_style_border_color(c, T_HAIR, 0);
    lv_obj_set_style_border_width(c, 1, 0);
    lv_obj_set_style_radius(c, UI_RADIUS, 0);
    lv_obj_set_style_pad_all(c, 22, 0);
    lv_obj_set_style_pad_row(c, 10, 0);
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
    // No corner clipping: it makes LVGL draw every card into an off-screen layer first, which
    // roughly doubles the cost of a full-screen redraw. Card content sits inside the padding anyway.
    lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
    return c;
}

static void chip_colors(chip_tone_t tone, lv_color_t *fg, lv_color_t *bg)
{
    switch (tone) {
    case CHIP_BLUE: *fg = T_BLUE_FG; *bg = T_BLUE_SOFT; break;
    case CHIP_WARM: *fg = T_WARM; *bg = T_WARM_SOFT; break;
    case CHIP_GOOD: *fg = T_GOOD; *bg = T_GOOD_SOFT; break;
    case CHIP_WARN: *fg = T_WARN; *bg = T_WARN_SOFT; break;
    default:        *fg = T_BRAND; *bg = T_BRAND_SOFT; break;
    }
}

// EB icon chip: rounded square, soft tone background, icon in the tone colour.
lv_obj_t *ui_chip(lv_obj_t *parent, const char *symbol, chip_tone_t tone, int size)
{
    lv_color_t fg, bg;
    chip_colors(tone, &fg, &bg);
    lv_obj_t *c = lv_obj_create(parent);
    lv_obj_remove_style_all(c);
    lv_obj_set_size(c, size, size);
    lv_obj_set_style_radius(c, size / 3, 0);
    lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(c, bg, 0);
    lv_obj_add_flag(c, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_t *i = ui_text(c, size >= 44 ? &font_icon_24 : &font_icon_20, fg, symbol);
    lv_obj_center(i);
    return c;
}

lv_obj_t *ui_dot(lv_obj_t *parent, lv_color_t color, int size)
{
    lv_obj_t *d = lv_obj_create(parent);
    lv_obj_remove_style_all(d);
    lv_obj_set_size(d, size, size);
    lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(d, color, 0);
    lv_obj_set_style_shadow_color(d, color, 0);
    lv_obj_set_style_shadow_width(d, size, 0);
    lv_obj_set_style_shadow_opa(d, LV_OPA_50, 0);
    return d;
}

lv_obj_t *ui_badge(lv_obj_t *parent, const char *s, lv_color_t fg, lv_color_t bg)
{
    lv_obj_t *b = lv_obj_create(parent);
    lv_obj_remove_style_all(b);
    lv_obj_set_size(b, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(b, bg, 0);
    lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_pad_hor(b, 10, 0);
    lv_obj_set_style_pad_ver(b, 4, 0);
    lv_obj_add_flag(b, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_t *l = ui_text(b, &font_mono_13, fg, s);
    lv_obj_set_style_text_letter_space(l, 1, 0);
    return b;
}

lv_obj_t *ui_pill_button(lv_obj_t *parent, const char *label, bool primary)
{
    lv_obj_t *b = lv_obj_create(parent);
    lv_obj_remove_style_all(b);
    lv_obj_set_size(b, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(b, primary ? T_WARM : T_BG, 0);
    lv_obj_set_style_border_color(b, primary ? T_WARM : T_LINE, 0);
    lv_obj_set_style_border_width(b, 1, 0);
    lv_obj_set_style_pad_hor(b, 26, 0);
    lv_obj_set_style_pad_ver(b, 14, 0);
    lv_obj_t *l = ui_text(b, &font_text_20, primary ? T_ON_ACCENT : T_INK, label);
    lv_obj_center(l);
    return b;
}

lv_obj_t *ui_sparkline(lv_obj_t *parent, const int *values, int n, lv_color_t color, int w, int h)
{
    lv_obj_t *ch = lv_chart_create(parent);
    lv_obj_remove_style_all(ch);
    lv_obj_set_size(ch, w, h);
    lv_chart_set_type(ch, LV_CHART_TYPE_LINE);
    lv_chart_set_point_count(ch, n);
    lv_chart_set_div_line_count(ch, 0, 0);
    int lo = values[0], hi = values[0];
    for (int i = 1; i < n; i++) { if (values[i] < lo) lo = values[i]; if (values[i] > hi) hi = values[i]; }
    int pad = (hi - lo) / 6 + 1;
    lv_chart_set_axis_range(ch, LV_CHART_AXIS_PRIMARY_Y, lo - pad, hi + pad);
    lv_obj_set_style_line_width(ch, 3, LV_PART_ITEMS);
    lv_obj_set_style_line_rounded(ch, true, LV_PART_ITEMS);
    lv_obj_set_style_width(ch, 0, LV_PART_INDICATOR);
    lv_obj_set_style_height(ch, 0, LV_PART_INDICATOR);
    lv_chart_series_t *s = lv_chart_add_series(ch, color, LV_CHART_AXIS_PRIMARY_Y);
    for (int i = 0; i < n; i++) lv_chart_set_next_value(ch, s, values[i]);
    lv_obj_add_flag(ch, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_remove_flag(ch, LV_OBJ_FLAG_CLICKABLE);
    return ch;
}

void ui_tappable(lv_obj_t *obj, lv_event_cb_t cb, void *user)
{
    lv_obj_add_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
    // Instant visual response on touch-down (no transform: transforms force a costly layer redraw).
    lv_obj_set_style_bg_color(obj, T_PANEL_HI, LV_STATE_PRESSED);
    lv_obj_set_style_border_color(obj, T_BRAND_DEEP, LV_STATE_PRESSED);
    if (cb) lv_obj_add_event_cb(obj, cb, LV_EVENT_CLICKED, user);
}

lv_obj_t *ui_card_header(lv_obj_t *card, const char *symbol, chip_tone_t tone, const char *label, const char *meta)
{
    lv_obj_t *row = ui_box(card, LV_FLEX_FLOW_ROW, 12);
    lv_obj_set_width(row, lv_pct(100));
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    ui_chip(row, symbol, tone, 36);
    lv_obj_t *e = ui_eyebrow(row, T_MUTED, label);
    lv_obj_set_flex_grow(e, 1);
    return meta ? ui_text(row, &font_text_16, T_FAINT, meta) : NULL;
}


bool g_ui_no_enter;

void ui_enter(lv_obj_t *obj, int delay_ms)
{
    // Cards used to fade and slide in one after another. Fading a card with content means drawing
    // it through an off-screen layer on every frame, which this panel cannot do smoothly, so new
    // screens now simply appear at once.
    (void)obj; (void)delay_ms;
}

static void untrack(lv_event_t *e) { lv_obj_t **ref = lv_event_get_user_data(e); if (*ref == lv_event_get_target(e)) *ref = NULL; }
void ui_track(lv_obj_t **ref, lv_obj_t *obj) { *ref = obj; lv_obj_add_event_cb(obj, untrack, LV_EVENT_DELETE, ref); }

lv_color_t ui_state_color(int s) { return s == 0 ? T_GOOD : s == 1 ? T_WARN : T_BAD; }

lv_obj_t *ui_temp_units(lv_obj_t *row, const weather_t *w, int v, bool large)
{
    lv_obj_t *col = ui_box(row, LV_FLEX_FLOW_COLUMN, large ? 6 : 2);
    char t[16];
    snprintf(t, sizeof(t), "C");
    ui_text(col, large ? &font_title_32 : &font_bold_20, T_INK, t);
    snprintf(t, sizeof(t), "%d°%c", wx_other_temp(w, v), wx_other_unit(w));
    ui_text(col, large ? &font_bold_20 : &font_text_16, T_MUTED, t);
    return col;
}

static lv_obj_t *chart_axes(lv_obj_t *parent, const int *values, int n, lv_color_t color, int w, int h, long t0, long t1, int kind);

lv_obj_t *ui_chart_axes(lv_obj_t *parent, const int *values, int n, lv_color_t color, int w, int h, long t0, long t1, bool week)
{
    return chart_axes(parent, values, n, color, w, h, t0, t1, week ? 1 : 0);
}

lv_obj_t *ui_chart_count(lv_obj_t *parent, const int *values, int n, lv_color_t color, int w, int h, long t0, long t1)
{
    return chart_axes(parent, values, n, color, w, h, t0, t1, 2);
}

// kind 0: dollars over a day, 1: dollars over a week, 2: a plain count over several weeks (dates below, tick marks).
static lv_obj_t *chart_axes(lv_obj_t *parent, const int *values, int n, lv_color_t color, int w, int h, long t0, long t1, int kind)
{
    bool week = kind == 1;
    int lo = values[0], hi = values[0];
    for (int i = 1; i < n; i++) { if (values[i] < lo) lo = values[i]; if (values[i] > hi) hi = values[i]; }
    int pad = (hi - lo) / 6 + 1;
    const int label_w = kind == 2 ? 52 : 66, axis_h = kind == 2 ? 24 : 18;
    lv_obj_t *box = lv_obj_create(parent);
    lv_obj_remove_style_all(box);
    lv_obj_set_size(box, w, h);
    lv_obj_add_flag(box, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_remove_flag(box, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *ch = ui_sparkline(box, values, n, color, w - label_w, h - axis_h);
    lv_obj_set_pos(ch, label_w, 0);
    lv_chart_set_div_line_count(ch, 3, 0);                        // faint lines at the three dollar labels
    lv_obj_set_style_line_color(ch, T_HAIR, LV_PART_MAIN);
    lv_obj_set_style_line_width(ch, 1, LV_PART_MAIN);

    // dollars: top, middle, bottom of the plotted range
    for (int k = 0; k < 3; k++) {
        long long v = (long long)(hi + pad) - (long long)(hi - lo + 2 * pad) * k / 2;
        char t[24];
        if (kind != 2) fmt_usd(t, sizeof(t), v * 100, false);
        else if (v >= 1000) snprintf(t, sizeof(t), "%lld,%03lld", v / 1000, v % 1000);
        else snprintf(t, sizeof(t), "%lld", v);
        lv_obj_t *l = ui_text(box, &font_mono_13, T_FAINT, t);
        lv_obj_set_width(l, label_w - 6);
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_RIGHT, 0);
        int lh = lv_font_get_line_height(&font_mono_13);
        lv_obj_set_pos(l, 0, k == 0 ? 0 : k == 1 ? (h - axis_h - lh) / 2 : h - axis_h - lh);
    }
    // time: start, middle, end
    for (int k = 0; k < 3; k++) {
        time_t tt = (time_t)(t0 + (t1 - t0) * k / 2);
        struct tm lt;
        localtime_r(&tt, &lt);
        char t[16];
        strftime(t, sizeof(t), kind == 2 ? "%b %e" : week ? "%a %e" : "%H:%M", &lt);
        if (kind == 0 && k == 2) snprintf(t, sizeof(t), "now");
        if (kind == 2) {                                            // a tick mark on the axis above each date
            lv_obj_t *tick = lv_obj_create(box);
            lv_obj_remove_style_all(tick);
            lv_obj_set_size(tick, 1, 6);
            lv_obj_set_style_bg_color(tick, T_FAINT, 0);
            lv_obj_set_style_bg_opa(tick, LV_OPA_COVER, 0);
            lv_obj_set_pos(tick, label_w + (w - label_w - 1) * k / 2, h - axis_h);
        }
        lv_obj_t *l = ui_text(box, &font_mono_13, T_FAINT, t);
        lv_obj_align(l, k == 0 ? LV_ALIGN_BOTTOM_LEFT : k == 1 ? LV_ALIGN_BOTTOM_MID : LV_ALIGN_BOTTOM_RIGHT, k == 0 ? label_w : k == 1 ? label_w / 2 : 0, 0);
    }
    return box;
}
