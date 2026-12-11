// Design tokens and shared components for every tinyDeskOS screen.
#pragma once

#include <stdbool.h>
#include "lvgl.h"
#include "ui_icons.h"
#include "data.h"

LV_FONT_DECLARE(font_clock_220);
LV_FONT_DECLARE(font_clock_120);
LV_FONT_DECLARE(font_num_56);
LV_FONT_DECLARE(font_num_40);
LV_FONT_DECLARE(font_title_40);
LV_FONT_DECLARE(font_title_32);
LV_FONT_DECLARE(font_text_16);
LV_FONT_DECLARE(font_text_18);
LV_FONT_DECLARE(font_text_20);
LV_FONT_DECLARE(font_text_24);
LV_FONT_DECLARE(font_text_28);
LV_FONT_DECLARE(font_bold_20);
LV_FONT_DECLARE(font_bold_24);
LV_FONT_DECLARE(font_bold_28);
LV_FONT_DECLARE(font_mono_13);
LV_FONT_DECLARE(font_mono_16);
LV_FONT_DECLARE(font_icon_20);
LV_FONT_DECLARE(font_icon_24);
LV_FONT_DECLARE(font_icon_32);
LV_FONT_DECLARE(font_icon_64);
LV_IMAGE_DECLARE(img_logo_30);

// Colours come from a runtime palette so the whole UI can switch between dark and
// light themes (design-system-df tokens). Never hard-code a colour in a screen: add a token.
enum { P_BG, P_BG_2, P_PANEL, P_PANEL_HI, P_INK, P_MUTED, P_FAINT, P_LINE, P_HAIR, P_BRAND, P_BRAND_DEEP,
       P_BRAND_SOFT, P_BLUE, P_BLUE_FG, P_BLUE_SOFT, P_WARM, P_WARM_SOFT, P_GOOD, P_GOOD_SOFT, P_WARN,
       P_WARN_SOFT, P_BAD, P_BAD_SOFT, P_HERO, P_HERO_LINE, P_TOAST, P_TOAST_HI, P_ON_ACCENT, P_COUNT };
extern lv_color_t g_pal[P_COUNT];
void ui_theme_set(bool light);
bool ui_theme_is_light(void);

// Looks: a set of colours (light and dark) and a corner radius, chosen under Settings, Appearance
// (setting "look"). Look 0 is this display's own theme from the config file.
#define UI_LOOKS 6
extern int g_radius;
const char *ui_look_name(int look);
uint32_t ui_look_colour(int look, bool light, int token);   // for the swatches on the settings page
int ui_look_radius(int look);
void ui_look_apply(void);
// The mark at the top left: the owner's own (sent from the Mac, kept in settings) or the built-in one.
#define UI_LOGO_DEFAULT 0      // what stands at the top left before anyone chose: 0 mark, 1 name, 2 nothing
#define UI_LOGO_H     30
#define UI_LOGO_W_MAX 240
const lv_image_dsc_t *ui_logo(void);
bool ui_logo_is_own(void);
void ui_logo_reload(void);
extern volatile bool g_look_dirty;                          // set by another task: appearance settings changed
                                   // after the setting changed

#define T_BG          g_pal[P_BG]
#define T_BG_2        g_pal[P_BG_2]
#define T_PANEL       g_pal[P_PANEL]
#define T_PANEL_HI    g_pal[P_PANEL_HI]
#define T_INK         g_pal[P_INK]
#define T_MUTED       g_pal[P_MUTED]
#define T_FAINT       g_pal[P_FAINT]
#define T_LINE        g_pal[P_LINE]
#define T_HAIR        g_pal[P_HAIR]
#define T_BRAND       g_pal[P_BRAND]        // violet: data
#define T_BRAND_DEEP  g_pal[P_BRAND_DEEP]
#define T_BRAND_SOFT  g_pal[P_BRAND_SOFT]
#define T_BLUE        g_pal[P_BLUE]
#define T_BLUE_FG     g_pal[P_BLUE_FG]
#define T_BLUE_SOFT   g_pal[P_BLUE_SOFT]
#define T_WARM        g_pal[P_WARM]         // orange: accent only
#define T_WARM_SOFT   g_pal[P_WARM_SOFT]
#define T_GOOD        g_pal[P_GOOD]
#define T_GOOD_SOFT   g_pal[P_GOOD_SOFT]
#define T_WARN        g_pal[P_WARN]
#define T_WARN_SOFT   g_pal[P_WARN_SOFT]
#define T_BAD         g_pal[P_BAD]
#define T_BAD_SOFT    g_pal[P_BAD_SOFT]
#define T_HERO        g_pal[P_HERO]         // violet-tinted hero card
#define T_HERO_LINE   g_pal[P_HERO_LINE]
#define T_TOAST       g_pal[P_TOAST]
#define T_TOAST_HI    g_pal[P_TOAST_HI]
#define T_ON_ACCENT   g_pal[P_ON_ACCENT]    // text on an orange fill

#define UI_RADIUS     g_radius
#define UI_GAP        16
#define UI_BAR_H      64

typedef enum { CHIP_VIOLET, CHIP_BLUE, CHIP_WARM, CHIP_GOOD, CHIP_WARN } chip_tone_t;

lv_obj_t *ui_box(lv_obj_t *parent, lv_flex_flow_t flow, int gap);
// Next to a large temperature: the unit letter on top, the other unit's value underneath.
lv_obj_t *ui_temp_units(lv_obj_t *row, const weather_t *w, int v, bool large);
lv_obj_t *ui_text(lv_obj_t *parent, const lv_font_t *font, lv_color_t color, const char *s);
lv_obj_t *ui_wrap(lv_obj_t *parent, const lv_font_t *font, lv_color_t color, const char *s);
lv_obj_t *ui_eyebrow(lv_obj_t *parent, lv_color_t color, const char *s);
lv_obj_t *ui_card(lv_obj_t *parent);
lv_obj_t *ui_chip(lv_obj_t *parent, const char *symbol, chip_tone_t tone, int size);
lv_obj_t *ui_dot(lv_obj_t *parent, lv_color_t color, int size);
lv_obj_t *ui_badge(lv_obj_t *parent, const char *s, lv_color_t fg, lv_color_t bg);
lv_obj_t *ui_pill_button(lv_obj_t *parent, const char *label, bool primary);
// A line chart with dollar values down the left and times along the bottom.
// `week` picks the time labels: weekdays for a 7-day line, clock times for a day.
lv_obj_t *ui_chart_axes(lv_obj_t *parent, const int *values, int n, lv_color_t color, int w, int h, long t0, long t1, bool week);
// The same for a plain count (followers): numbers down the left, dates and tick marks along the bottom.
lv_obj_t *ui_chart_count(lv_obj_t *parent, const int *values, int n, lv_color_t color, int w, int h, long t0, long t1);
lv_obj_t *ui_sparkline(lv_obj_t *parent, const int *values, int n, lv_color_t color, int w, int h);

// Pressed feedback (scale + brighten) and a click callback for any tappable object.
void ui_tappable(lv_obj_t *obj, lv_event_cb_t cb, void *user);

// Card header row: chip + eyebrow on the left, optional right-aligned meta text. Returns the meta label.
lv_obj_t *ui_card_header(lv_obj_t *card, const char *symbol, chip_tone_t tone, const char *label, const char *meta);

// Fade + slide-up entrance, staggered by delay_ms.
void ui_enter(lv_obj_t *obj, int delay_ms);

lv_color_t ui_state_color(int svc_state);

// Lucide icon for a weather condition (wx_t); night picks the moon variants.
const char *ui_wx_icon(int cond, bool night);
lv_color_t ui_wx_color(int cond, bool night);

// Sets *ref to NULL when obj is deleted, so pointers to widgets never dangle.
void ui_track(lv_obj_t **ref, lv_obj_t *obj);
