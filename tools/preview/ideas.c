// Pictures of ideas that are not built: drawn with the real tinyDeskOS parts, every figure and name made up.
// Only the Mac preview compiles this file; nothing here goes onto the display.
#include <stdio.h>
#include <string.h>
#include "ui_internal.h"

#define DOT "\xC2\xB7"
static lv_obj_t *row(lv_obj_t *p, int gap)
{
    lv_obj_t *r = ui_box(p, LV_FLEX_FLOW_ROW, gap);
    lv_obj_set_width(r, lv_pct(100));
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    return r;
}
static lv_obj_t *col(lv_obj_t *p, int gap) { lv_obj_t *c = ui_box(p, LV_FLEX_FLOW_COLUMN, gap); lv_obj_set_flex_grow(c, 1); return c; }
static lv_obj_t *card(lv_obj_t *p, int w)
{
    lv_obj_t *c = ui_card(p);
    lv_obj_set_height(c, lv_pct(100));
    if (w) lv_obj_set_width(c, w); else lv_obj_set_flex_grow(c, 1);
    return c;
}
static void grow(lv_obj_t *p) { lv_obj_set_flex_grow(ui_box(p, LV_FLEX_FLOW_ROW, 0), 1); }
static void hair(lv_obj_t *p)
{
    lv_obj_t *h = ui_box(p, LV_FLEX_FLOW_ROW, 0);
    lv_obj_set_size(h, lv_pct(100), 1);
    lv_obj_set_style_bg_color(h, T_HAIR, 0);
    lv_obj_set_style_bg_opa(h, LV_OPA_COVER, 0);
}
static lv_obj_t *fill(lv_obj_t *p, int w, int h, lv_color_t c, int radius)
{
    lv_obj_t *b = ui_box(p, LV_FLEX_FLOW_ROW, 0);
    lv_obj_set_size(b, w, h);
    lv_obj_set_style_bg_color(b, c, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(b, radius, 0);
    return b;
}
static void bar(lv_obj_t *p, int w, int pct, lv_color_t c)
{
    lv_obj_t *t = fill(p, w, 14, T_PANEL_HI, 7);
    fill(t, w * pct / 100, 14, c, 7);
}
static lv_obj_t *stat(lv_obj_t *p, const char *label, const char *value, const char *sub, lv_color_t c)
{
    lv_obj_t *s = ui_card(p);
    lv_obj_set_flex_grow(s, 1);
    lv_obj_set_style_pad_all(s, 18, 0);
    lv_obj_set_style_pad_row(s, 4, 0);
    ui_eyebrow(s, T_MUTED, label);
    ui_text(s, &font_title_40, c, value);
    ui_text(s, &font_text_16, T_MUTED, sub);
    return s;
}
// A task-like line: ring or check, title, small line under it, optional badge on the right.
static lv_obj_t *line(lv_obj_t *p, int state, const char *title, const char *sub, const char *badge, lv_color_t bc, lv_color_t bb)
{
    lv_obj_t *r = row(p, 14);
    lv_obj_set_style_pad_ver(r, 6, 0);
    if (state == 1) ui_text(r, &font_icon_32, T_GOOD, IC_CIRCLE_CHECK);
    else if (state == 0 || state == 2) {
        lv_obj_t *ring = fill(r, 30, 30, T_PANEL, 15);
        lv_obj_set_style_bg_opa(ring, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(ring, 2, 0);
        lv_obj_set_style_border_color(ring, state == 2 ? T_WARM : T_MUTED, 0);
    }
    lv_obj_t *c = col(r, 2);
    lv_obj_t *t = ui_wrap(c, &font_text_20, state == 1 ? T_FAINT : T_INK, title);
    if (state == 1) lv_obj_set_style_text_decor(t, LV_TEXT_DECOR_STRIKETHROUGH, 0);
    if (sub) ui_text(c, &font_mono_13, T_FAINT, sub);
    if (badge) ui_badge(r, badge, bc, bb);
    return r;
}
static lv_obj_t *avatar(lv_obj_t *p, const char *ini, lv_color_t c)
{
    lv_obj_t *a = fill(p, 44, 44, c, 22);
    lv_obj_set_flex_align(a, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    ui_text(a, &font_bold_20, lv_color_white(), ini);
    return a;
}
static void note(lv_obj_t *p, const char *s) { ui_wrap(p, &font_text_16, T_MUTED, s); }

// 1 ---------------------------------------------------------------- today's three
static void today3(lv_obj_t *body)
{
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_ROW);
    lv_obj_t *l = card(body, 540);
    ui_card_header(l, IC_LIST, CHIP_WARM, "My tasks", "3 due today or overdue");
    lv_obj_t *box = ui_box(l, LV_FLEX_FLOW_COLUMN, 2);
    lv_obj_set_width(box, lv_pct(100));
    lv_obj_set_style_bg_color(box, T_HERO, 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(box, 16, 0);
    lv_obj_set_style_pad_all(box, 14, 0);
    lv_obj_t *h = row(box, 10);
    lv_obj_set_flex_grow(ui_eyebrow(h, T_BRAND, "Today's three"), 1);
    ui_text(h, &font_mono_13, T_BRAND, "1 OF 3 DONE " DOT " 50 MIN FOCUS");
    line(box, 1, "Send the revised proposal to Northwind", "SALES", NULL, T_INK, T_BG);
    line(box, 2, "Approve the November invoices", "FINANCE  today", NULL, T_INK, T_BG);
    line(box, 0, "Prepare the board slides for Thursday", "STRATEGY  this week", NULL, T_INK, T_BG);
    lv_obj_t *tabs = row(l, 8);
    const char *T[] = { "P1 " DOT " 13", "P2 " DOT " 27", "P3 " DOT " 6", "P4 " DOT " 1" };
    for (int i = 0; i < 4; i++) { lv_obj_t *b = ui_pill_button(tabs, T[i], !i); lv_obj_set_style_pad_hor(b, 16, 0); lv_obj_set_style_pad_ver(b, 9, 0); }
    line(l, 0, "Review the hosting contract renewal", "LEGAL  this week", NULL, T_INK, T_BG);
    line(l, 0, "Answer Dana on the pilot scope", "SALES  this week", NULL, T_INK, T_BG);
    line(l, 0, "Read the Q4 hiring plan", "HIRING  next week", NULL, T_INK, T_BG);

    lv_obj_t *r = card(body, 0);
    lv_obj_set_style_pad_all(r, 28, 0);
    lv_obj_t *top = row(r, 10);
    ui_badge(top, "P1", T_BRAND, T_BRAND_SOFT);
    lv_obj_set_flex_grow(ui_eyebrow(top, T_MUTED, "Legal"), 1);
    ui_badge(top, "this week", T_MUTED, T_PANEL_HI);
    ui_wrap(r, &font_title_32, T_INK, "Review the hosting contract renewal");
    lv_obj_t *a = row(r, 12);
    ui_pill_button(a, "Mark done", true);
    ui_pill_button(a, "Focus on this", false);
    lv_obj_t *pin = ui_pill_button(a, "Add to today", false);
    lv_obj_set_style_border_color(pin, T_BRAND, 0);
    lv_obj_set_style_border_width(pin, 2, 0);
    grow(r);
    note(r, "New: \"Add to today\" pins up to three tasks. They stay at the top of the task tile and the Tasks page until midnight, "
            "and focus sessions started from them are counted on the line above. Nothing is written to Slack.");
}

// 2 ---------------------------------------------------------------- focus per area
static void focus_area(lv_obj_t *body)
{
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_ROW);
    lv_obj_t *l = card(body, 0);
    ui_card_header(l, IC_TARGET, CHIP_VIOLET, "Focus by area " DOT " this week", "11 h 20 min in 14 sessions");
    const char *A[] = { "Operations", "Strategy", "Sales", "Finance", "People", "No area" };
    const char *H[] = { "4 h 30", "2 h 50", "1 h 40", "1 h 10", "40 min", "30 min" };
    const int P[] = { 100, 63, 37, 26, 15, 11 };
    for (int i = 0; i < 6; i++) {
        lv_obj_t *r = row(l, 16);
        lv_obj_set_style_pad_ver(r, 10, 0);
        lv_obj_set_width(ui_text(r, &font_text_20, T_INK, A[i]), 120);
        bar(r, 420, P[i], i == 5 ? T_FAINT : T_BRAND);
        ui_text(r, &font_mono_16, T_MUTED, H[i]);
    }
    grow(l);
    note(l, "Against last week: Operations up 1 h 10, Sales down 50 min.");
    lv_obj_t *r = card(body, 420);
    ui_card_header(r, IC_SHIELD_CHECK, CHIP_GOOD, "What the log keeps", NULL);
    lv_obj_t *sw = row(r, 12);
    lv_obj_set_flex_grow(ui_wrap(sw, &font_text_20, T_INK, "Keep the area with each session"), 1);
    lv_obj_t *t = fill(sw, 58, 32, T_GOOD, 16);
    lv_obj_set_style_pad_all(t, 4, 0);
    lv_obj_set_flex_align(t, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    fill(t, 24, 24, lv_color_white(), 12);
    note(r, "Off unless you switch it on in Settings.");
    hair(r);
    ui_eyebrow(r, T_GOOD, "Kept");
    ui_wrap(r, &font_text_18, T_INK, "Start, length, how it ended, pauses, and the area word (\"Finance\").");
    ui_eyebrow(r, T_WARM, "Never kept");
    ui_wrap(r, &font_text_18, T_INK, "The task title, people, notes.");
    grow(r);
    note(r, "The export to the Mac gets one more column: area.");
}

// 3 ---------------------------------------------------------------- end-of-day wrap
static void day_wrap(lv_obj_t *body)
{
    lv_obj_t *s = row(body, UI_GAP);
    stat(s, "Tasks ticked", "5", "2 of today's three", T_GOOD);
    stat(s, "Focus", "2 h 40", "3 sessions, 1 ended early", T_BRAND);
    stat(s, "Meetings", "4", "3 h 15 min in calls", T_INK);
    stat(s, "Pipeline", "+1 deal", "1 moved to proposal", T_WARM);
    lv_obj_t *b = row(body, UI_GAP);
    lv_obj_set_flex_grow(b, 1);
    lv_obj_set_style_flex_cross_place(b, LV_FLEX_ALIGN_START, 0);
    lv_obj_t *l = card(b, 0);
    ui_card_header(l, IC_ROTATE_CW, CHIP_WARM, "Rolls over to tomorrow", "3 open");
    line(l, 2, "Approve the November invoices", "FINANCE  was due today", "OVERDUE", T_WARM, T_WARM_SOFT);
    line(l, 0, "Prepare the board slides for Thursday", "STRATEGY  one of today's three", NULL, T_INK, T_BG);
    line(l, 0, "Answer Dana on the pilot scope", "SALES  this week", NULL, T_INK, T_BG);
    lv_obj_t *r = card(b, 440);
    ui_card_header(r, IC_SUNRISE, CHIP_BLUE, "Tomorrow", "Thursday");
    ui_wrap(r, &font_bold_24, T_INK, "First call 09:30, board prep");
    ui_wrap(r, &font_text_18, T_MUTED, "5 meetings. Free from 13:00 to 14:30. Rain until about 10.");
    grow(r);
    lv_obj_t *a = row(r, 12);
    ui_pill_button(a, "Good night", true);
    ui_pill_button(a, "Not today", false);
    lv_obj_set_height(l, lv_pct(100)); lv_obj_set_height(r, lv_pct(100));
}

// 4 ---------------------------------------------------------------- meeting prep card
static void prep(lv_obj_t *body)
{
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_ROW);
    lv_obj_t *l = card(body, 0);
    lv_obj_set_style_border_color(l, T_WARM, 0);
    lv_obj_set_style_border_width(l, 2, 0);
    lv_obj_t *h = row(l, 12);
    ui_chip(h, IC_VIDEO, CHIP_WARM, 48);
    lv_obj_t *hc = col(h, 2);
    ui_eyebrow(hc, T_WARM, "Starts in 5 min " DOT " 10:51 " DOT " 30 min");
    ui_text(hc, &font_title_32, T_INK, "AI strategy call");
    ui_badge(h, "GOOGLE MEET", T_BLUE_FG, T_BLUE_SOFT);
    lv_obj_t *p = row(l, 10);
    avatar(p, "DW", T_BRAND); ui_text(p, &font_text_20, T_INK, "Dana Whitfield");
    ui_text(p, &font_text_16, T_MUTED, "Northwind Manufacturing");
    hair(l);
    ui_eyebrow(l, T_MUTED, "Your open tasks that mention Dana or Northwind");
    line(l, 2, "Send the revised proposal to Northwind", "P1  SALES  today", "DUE TODAY", T_WARM, T_WARM_SOFT);
    line(l, 0, "Answer Dana on the pilot scope", "P1  SALES  this week", NULL, T_INK, T_BG);
    line(l, 0, "Ask Northwind for two reference contacts", "P2  SALES  next week", NULL, T_INK, T_BG);
    grow(l);
    lv_obj_t *a = row(l, 12);
    ui_pill_button(a, "Got it", true);
    ui_pill_button(a, "Show the tasks", false);
    lv_obj_t *r = card(body, 400);
    ui_card_header(r, IC_HANDSHAKE, CHIP_VIOLET, "The deal", "HubSpot");
    ui_wrap(r, &font_bold_24, T_INK, "Northwind " DOT " AI pilot");
    ui_text(r, &font_title_40, T_INK, "$24,000");
    ui_badge(r, "PROPOSAL " DOT " 12 DAYS IN STAGE", T_BRAND, T_BRAND_SOFT);
    ui_wrap(r, &font_text_18, T_MUTED, "Last change 3 days ago. Close date Dec 19.");
    hair(r);
    ui_eyebrow(r, T_MUTED, "Last time you met");
    ui_wrap(r, &font_text_18, T_INK, "Nov 26, 45 min, same people.");
    grow(r);
    note(r, "Found with the task search by name and company. Nothing is read that the display does not already have.");
}

// 5 ---------------------------------------------------------------- free-time finder
static void free_time(lv_obj_t *body)
{
    lv_obj_t *c = ui_card(body);
    lv_obj_set_width(c, lv_pct(100));
    lv_obj_set_flex_grow(c, 1);
    ui_card_header(c, IC_CALENDAR, CHIP_BLUE, "Today " DOT " meetings and free time", "2 h 20 min free in blocks of 50 min or more");
    lv_obj_t *hl = row(c, 16);
    lv_obj_set_style_bg_color(hl, T_HERO, 0); lv_obj_set_style_bg_opa(hl, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(hl, 16, 0); lv_obj_set_style_pad_all(hl, 18, 0);
    lv_obj_t *t = col(hl, 2);
    ui_eyebrow(t, T_BRAND, "Next free block");
    ui_text(t, &font_title_32, T_INK, "13:00 to 14:30 " DOT " 90 min");
    ui_text(t, &font_text_16, T_MUTED, "Starts in 1 h 20 min, after the pipeline review");
    ui_pill_button(hl, "Remind me at 13:00", false);
    ui_pill_button(hl, "Start 50 min focus now", true);
    // the day as one strip, 08:00 to 18:00
    static const struct { int from, to, kind; const char *name; } B[] = {
        { 0, 90, 0, "free" }, { 90, 150, 1, "Stand-up" }, { 150, 171, 0, "" }, { 171, 201, 1, "AI call" }, { 201, 254, 0, "free" },
        { 254, 300, 1, "Pipeline" }, { 300, 390, 2, "FREE 90 MIN" }, { 390, 450, 1, "Demo" }, { 450, 500, 0, "free" }, { 500, 560, 1, "1:1" }, { 560, 600, 0, "" } };
    lv_obj_t *strip = row(c, 4);
    lv_obj_set_style_margin_top(strip, 18, 0);
    for (int i = 0; i < 11; i++) {
        lv_obj_t *b = fill(strip, (B[i].to - B[i].from) * 1140 / 600, 92, B[i].kind == 1 ? T_BLUE_SOFT : B[i].kind == 2 ? T_BRAND_SOFT : T_PANEL_HI, 10);
        if (B[i].kind == 2) { lv_obj_set_style_border_color(b, T_BRAND, 0); lv_obj_set_style_border_width(b, 2, 0); }
        lv_obj_set_flex_align(b, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        ui_text(b, &font_mono_13, B[i].kind == 1 ? T_BLUE_FG : B[i].kind == 2 ? T_BRAND : T_FAINT, B[i].name);
    }
    lv_obj_t *ax = row(c, 0);
    lv_obj_set_flex_align(ax, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    const char *HRS[] = { "08", "10", "12", "14", "16", "18" };
    for (int i = 0; i < 6; i++) ui_text(ax, &font_mono_13, T_FAINT, HRS[i]);
    grow(c);
    note(c, "On the dashboard this would be one line in the Now & Next tile: \"Free 13:00 to 14:30\" with a Focus button. "
            "Blocks with nobody else invited count as free, the same rule the clash warning uses.");
}

// 6 ---------------------------------------------------------------- weekly scorecard
static void scorecard(lv_obj_t *body)
{
    lv_obj_t *c = ui_card(body);
    lv_obj_set_width(c, lv_pct(100));
    lv_obj_set_flex_grow(c, 1);
    ui_card_header(c, IC_GAUGE, CHIP_VIOLET, "Scorecard " DOT " week 50", "5 of 7 on target " DOT " from your sheet, read-only");
    static const struct { const char *m, *goal, *now; int ok; int v[6]; } M[] = {
        { "New qualified leads", "8", "11", 1, { 6, 7, 9, 8, 10, 11 } },
        { "Proposals sent", "3", "2", 0, { 3, 4, 3, 2, 3, 2 } },
        { "Billable hours", "320", "334", 1, { 300, 310, 322, 318, 329, 334 } },
        { "Projects on time", "90%", "94%", 1, { 88, 90, 91, 92, 92, 94 } },
        { "Cash collected", "$60k", "$71k", 1, { 52, 58, 61, 49, 66, 71 } },
        { "Open support tickets", "under 10", "14", 0, { 8, 9, 9, 11, 12, 14 } },
        { "Newsletter subscribers", "+25", "+31", 1, { 18, 22, 20, 27, 29, 31 } } };
    lv_obj_t *h = row(c, 12);
    lv_obj_set_flex_grow(ui_eyebrow(h, T_FAINT, "Measure"), 1);
    lv_obj_set_width(ui_eyebrow(h, T_FAINT, "Goal"), 130);
    lv_obj_set_width(ui_eyebrow(h, T_FAINT, "This week"), 130);
    lv_obj_set_width(ui_eyebrow(h, T_FAINT, "Last 6 weeks"), 170);
    lv_obj_set_width(ui_eyebrow(h, T_FAINT, ""), 110);
    for (int i = 0; i < 7; i++) {
        hair(c);
        lv_obj_t *r = row(c, 12);
        lv_obj_set_style_pad_ver(r, 5, 0);
        lv_obj_set_flex_grow(ui_text(r, &font_text_20, T_INK, M[i].m), 1);
        lv_obj_set_width(ui_text(r, &font_text_20, T_MUTED, M[i].goal), 130);
        lv_obj_set_width(ui_text(r, &font_bold_24, M[i].ok ? T_INK : T_WARM, M[i].now), 130);
        lv_obj_t *sp = ui_box(r, LV_FLEX_FLOW_ROW, 0); lv_obj_set_size(sp, 170, 36);
        ui_sparkline(sp, M[i].v, 6, M[i].ok ? T_BRAND : T_WARM, 150, 34);
        lv_obj_t *bw = ui_box(r, LV_FLEX_FLOW_ROW, 0); lv_obj_set_width(bw, 110);
        ui_badge(bw, M[i].ok ? "ON TARGET" : "OFF", M[i].ok ? T_GOOD : T_WARM, M[i].ok ? T_GOOD_SOFT : T_WARM_SOFT);
    }
}

// 7 ---------------------------------------------------------------- cash and invoices
static void cash(lv_obj_t *body)
{
    lv_obj_t *s = row(body, UI_GAP);
    stat(s, "Owed to you", "$84,200", "11 open invoices", T_INK);
    stat(s, "Overdue", "$18,400", "3 invoices, oldest 34 days", T_WARM);
    stat(s, "Due this week", "$22,750", "4 invoices", T_BRAND);
    stat(s, "You owe", "$9,300", "2 bills, none late", T_INK);
    lv_obj_t *c = ui_card(body);
    lv_obj_set_width(c, lv_pct(100));
    lv_obj_set_flex_grow(c, 1);
    ui_card_header(c, IC_CHART_CANDLESTICK, CHIP_WARM, "Overdue invoices", "QuickBooks, read-only " DOT " updated 10:30");
    static const char *I[][4] = { { "Acme Machining", "Invoice 1042 " DOT " sent Nov 5", "$9,800", "34 DAYS LATE" },
                                  { "Harbor Logistics", "Invoice 1057 " DOT " sent Nov 18", "$5,400", "21 DAYS LATE" },
                                  { "Bluefield Dental", "Invoice 1063 " DOT " sent Nov 27", "$3,200", "12 DAYS LATE" } };
    for (int i = 0; i < 3; i++) {
        if (i) hair(c);
        lv_obj_t *r = row(c, 16);
        lv_obj_set_style_pad_ver(r, 8, 0);
        lv_obj_t *t = col(r, 2);
        ui_text(t, &font_bold_20, T_INK, I[i][0]);
        ui_text(t, &font_text_16, T_MUTED, I[i][1]);
        ui_text(r, &font_bold_24, T_INK, I[i][2]);
        ui_badge(r, I[i][3], T_WARM, T_WARM_SOFT);
    }
    grow(c);
    note(c, "The display would only read totals and the invoice list. It cannot send, change or pay anything, amounts never go into the log, "
            "and the tile can hide the figures behind a tap, as the portfolio does.");
}

// 8 ---------------------------------------------------------------- team out today
static void team_out(lv_obj_t *body)
{
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_ROW);
    lv_obj_t *l = card(body, 0);
    ui_card_header(l, IC_USERS, CHIP_BLUE, "Out today", "3 of 24");
    static const char *P[][3] = { { "MR", "Maya Rivera", "Holiday " DOT " back Monday" }, { "TB", "Tom Becker", "Sick " DOT " today" }, { "PS", "Priya Shah", "Half day " DOT " out from 13:00" } };
    for (int i = 0; i < 3; i++) {
        lv_obj_t *r = row(l, 14);
        lv_obj_set_style_pad_ver(r, 8, 0);
        avatar(r, P[i][0], i == 1 ? T_WARM : T_BLUE);
        lv_obj_t *t = col(r, 2);
        ui_text(t, &font_bold_20, T_INK, P[i][1]);
        ui_text(t, &font_text_16, T_MUTED, P[i][2]);
        if (!i) ui_badge(r, "IN YOUR 14:09 DEMO", T_WARM, T_WARM_SOFT);
    }
    grow(l);
    note(l, "Read-only from BambooHR's who's-out list: names and dates, no reasons beyond the leave type, nothing about pay or records.");
    lv_obj_t *r = card(body, 440);
    ui_card_header(r, IC_CALENDAR, CHIP_VIOLET, "Rest of the week", NULL);
    static const char *D[][2] = { { "Thu", "Maya Rivera" }, { "Fri", "Maya Rivera, Jonas Keller" }, { "Mon", "Nobody" }, { "Tue", "Elena Costa (until Jan 2)" } };
    for (int i = 0; i < 4; i++) {
        lv_obj_t *x = row(r, 14);
        lv_obj_set_style_pad_ver(x, 8, 0);
        lv_obj_set_width(ui_text(x, &font_mono_16, T_BRAND, D[i][0]), 50);
        lv_obj_set_flex_grow(ui_wrap(x, &font_text_20, i == 2 ? T_FAINT : T_INK, D[i][1]), 1);
    }
    grow(r);
    note(r, "On the dashboard: one line, \"3 out today\", in the Now & Next tile.");
}

// 9 ---------------------------------------------------------------- quick capture
static void capture(lv_obj_t *body)
{
    lv_obj_t *top = row(body, UI_GAP);
    lv_obj_set_flex_grow(top, 1);
    lv_obj_t *l = card(top, 0);
    lv_obj_set_style_pad_all(l, 16, 0);
    lv_obj_t *f = row(l, 10);
    lv_obj_t *box = row(f, 10);
    lv_obj_set_flex_grow(box, 1); lv_obj_set_height(box, 56);
    lv_obj_set_style_bg_color(box, T_BG, 0); lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(box, 14, 0); lv_obj_set_style_border_color(box, T_BRAND, 0); lv_obj_set_style_border_width(box, 2, 0);
    lv_obj_set_style_pad_hor(box, 16, 0);
    ui_eyebrow(box, T_BRAND, "Note");
    ui_text(box, &font_text_20, T_INK, "ask dana about the second site|");
    ui_pill_button(f, "Keep", true);
    ui_eyebrow(l, T_FAINT, "Waiting for the Mac " DOT " 2 notes");
    line(l, -1, "call the bank about the card limit", "today 09:12", NULL, T_INK, T_BG);
    line(l, -1, "idea: desk display for the meeting room", "yesterday 17:40", NULL, T_INK, T_BG);
    lv_obj_t *r = card(top, 380);
    ui_card_header(r, IC_PENCIL, CHIP_VIOLET, "Where notes go", NULL);
    ui_wrap(r, &font_text_18, T_INK, "Kept on the display, then copied to a text file on your Mac with one command, like the focus export.");
    note(r, "Adding them to your Slack canvas would be a second write permission. That stays off unless you say so.");
    static const char *const K[] = { "q", "w", "e", "r", "t", "y", "u", "i", "o", "p", "\n", "a", "s", "d", "f", "g", "h", "j", "k", "l", "\n",
                                     "z", "x", "c", "v", "b", "n", "m", ",", ".", "Del", "\n", "123", "Space", "Done", "" };
    lv_obj_t *k = lv_buttonmatrix_create(body);
    lv_obj_remove_style_all(k);
    lv_obj_set_size(k, lv_pct(100), 270);
    lv_obj_set_style_pad_row(k, 8, 0); lv_obj_set_style_pad_column(k, 8, 0);
    lv_obj_set_style_text_font(k, &font_text_28, LV_PART_ITEMS); lv_obj_set_style_text_color(k, T_INK, LV_PART_ITEMS);
    lv_obj_set_style_bg_color(k, T_PANEL_HI, LV_PART_ITEMS); lv_obj_set_style_bg_opa(k, LV_OPA_COVER, LV_PART_ITEMS);
    lv_obj_set_style_radius(k, 14, LV_PART_ITEMS);
    lv_buttonmatrix_set_map(k, (const char **)K);
    lv_buttonmatrix_set_button_width(k, 28, 2); lv_buttonmatrix_set_button_width(k, 29, 2); lv_buttonmatrix_set_button_width(k, 30, 6); lv_buttonmatrix_set_button_width(k, 31, 2);
}

// 10 --------------------------------------------------------------- Mac companion
static void companion(lv_obj_t *body)
{
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_ROW);
    lv_obj_t *l = card(body, 0);
    lv_obj_set_style_bg_color(l, T_HERO, 0);
    lv_obj_set_style_border_color(l, T_HERO_LINE, 0);
    lv_obj_set_flex_align(l, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    ui_chip(l, IC_VIDEO, CHIP_WARM, 72);
    ui_eyebrow(l, T_WARM, "Set from the Mac " DOT " 10:51");
    ui_text(l, &font_title_40, T_INK, "On a call");
    ui_text(l, &font_text_24, T_MUTED, "until about 11:30");
    lv_obj_set_style_margin_top(ui_text(l, &font_text_16, T_FAINT, "Notifications are held. Tap anywhere to go back to the dashboard."), 24, 0);
    lv_obj_t *r = card(body, 440);
    ui_card_header(r, IC_MONITOR, CHIP_VIOLET, "Menu on the Mac", "sample");
    static const char *A[][2] = { { "Start focus " DOT " 25, 50 or 90 min", "The display shows the ring; no need to reach over" },
                                  { "Show \"On a call\"", "A door sign for the room, until you clear it" },
                                  { "Send a note to the display", "A line of text as a notification" },
                                  { "Fetch the focus log and notes", "Replaces the two export commands" } };
    for (int i = 0; i < 4; i++) {
        if (i) hair(r);
        lv_obj_t *t = ui_box(r, LV_FLEX_FLOW_COLUMN, 2); lv_obj_set_width(t, lv_pct(100)); lv_obj_set_style_pad_ver(t, 4, 0);
        ui_wrap(t, &font_bold_20, T_INK, A[i][0]);
        ui_wrap(t, &font_text_16, T_MUTED, A[i][1]);
    }
    grow(r);
    note(r, "The display still never listens: it asks the Mac every 30 s, as it does for updates. The helper also keeps the Wi-Fi log all day.");
}

// 11 --------------------------------------------------------------- home view extras
static void home(lv_obj_t *body)
{
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_ROW);
    lv_obj_t *a = card(body, 0);
    ui_card_header(a, IC_ROTATE_CW, CHIP_GOOD, "Bins", "put out the evening before");
    ui_text(a, &font_title_32, T_WARM, "Paper " DOT " tomorrow");
    ui_text(a, &font_text_18, T_MUTED, "Thursday, Dec 10");
    hair(a);
    line(a, -1, "Residual waste", "Mon, Dec 14", NULL, T_INK, T_BG);
    line(a, -1, "Recycling", "Wed, Dec 16", NULL, T_INK, T_BG);
    line(a, -1, "Organic", "Fri, Dec 18", NULL, T_INK, T_BG);
    grow(a);
    note(a, "From your town's collection calendar, added as one more calendar link.");
    lv_obj_t *b = card(body, 0);
    ui_card_header(b, IC_BELL, CHIP_WARM, "Birthdays", "next 30 days");
    lv_obj_t *r = row(b, 14); avatar(r, "M", T_WARM);
    lv_obj_t *t = col(r, 2); ui_text(t, &font_bold_24, T_INK, "Mia turns 9"); ui_text(t, &font_text_16, T_WARM, "Saturday " DOT " in 3 days");
    hair(b);
    line(b, -1, "Grandpa Karl, 78", "Dec 21 " DOT " in 12 days", NULL, T_INK, T_BG);
    line(b, -1, "Jonas", "Jan 4 " DOT " in 26 days", NULL, T_INK, T_BG);
    grow(b);
    note(b, "From the birthdays calendar on your phone. Shown only in the personal view.");
    lv_obj_t *c = card(body, 0);
    ui_card_header(c, IC_SUN, CHIP_BLUE, "School", NULL);
    ui_text(c, &font_title_32, T_INK, "Holidays in 12 days");
    ui_text(c, &font_text_18, T_MUTED, "Christmas break, Dec 21 to Jan 6");
    bar(c, 320, 70, T_BLUE);
    hair(c);
    line(c, -1, "Parent evening", "Tue, Dec 15 " DOT " 18:30", NULL, T_INK, T_BG);
    line(c, -1, "No school: teacher training", "Fri, Dec 18", NULL, T_INK, T_BG);
    grow(c);
    note(c, "From the school's public calendar link.");
}

lv_obj_t *idea_build(int n)
{
    static const struct { const char *title, *sub; void (*fn)(lv_obj_t *); } I[] = {
        { "Today's three", "Idea 1 " DOT " made-up tasks", today3 }, { "Focus by area", "Idea 2 " DOT " made-up figures", focus_area },
        { "Your day, wrapped", "Idea 3 " DOT " shown once at 18:00 " DOT " made-up figures", day_wrap }, { "Meeting prep", "Idea 4 " DOT " pops up 5 min before a call " DOT " made-up names", prep },
        { "Free time", "Idea 5 " DOT " made-up meetings", free_time }, { "Weekly scorecard", "Idea 6 " DOT " made-up figures", scorecard },
        { "Cash and invoices", "Idea 7 " DOT " made-up figures", cash }, { "Team out", "Idea 8 " DOT " made-up names", team_out },
        { "Quick note", "Idea 9 " DOT " typed on the display", capture }, { "Mac companion", "Idea 10 " DOT " what the display shows", companion },
        { "Home", "Idea 11 " DOT " personal view " DOT " made-up dates", home } };
    lv_obj_t *body;
    lv_obj_t *scr = ui_screen_new(I[n].title, I[n].sub, &body);
    I[n].fn(body);
    return scr;
}
