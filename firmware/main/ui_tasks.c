// Tasks from the Slack canvas: the dashboard tile and the Tasks screen. A tap on the circle ticks a
// task (it stays in place, struck through); a tap on the task opens it large with its context.
#include <stdio.h>
#include <string.h>
#include "data.h"
#include "tk_api.h"
#include "ui_internal.h"

static int s_tab = 1;            // the priority shown
static uint32_t s_sel;           // key of the task open on the Tasks screen (0 = the first open one)
static bool s_scr;               // the callbacks below were set up by the Tasks screen (not the tile)
static lv_obj_t *s_list;
static int s_keep_y = -1;        // scroll position of the list to keep over a redraw
static char s_q[40];             // what is searched for; empty = the priority lists
static bool s_due;               // the quick pick "due today or overdue" instead of words
static bool s_typing;            // the search page with its keyboard is open
static int s_tile_y;             // how far the dashboard tile's list is scrolled
static lv_obj_t *s_tile_list, *s_tile_more, *s_field, *s_results;

static bool finding(void) { return s_q[0] || s_due; }
static void find_reset(void) { s_q[0] = 0; s_due = s_typing = false; }

// `w` (n letters) somewhere in `hay`, capitals and small letters alike.
static char lc(char c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static bool has(const char *hay, const char *w, int n)
{
    for (; *hay; hay++) {
        int i = 0;
        while (i < n && hay[i] && lc(hay[i]) == lc(w[i])) i++;
        if (i == n) return true;
    }
    return false;
}

// Every word typed has to turn up somewhere in the task: title, area, people, due date, source or note.
static bool match(const task_t *t)
{
    if (s_due) return t->urgent && !t->done;
    const char *p = s_q;
    while (*p) {
        while (*p == ' ') p++;
        int n = (int)strcspn(p, " ");
        if (!n) break;
        if (!has(t->title, p, n) && !has(t->area, p, n) && !has(t->who, p, n) && !has(t->due, p, n) && !has(t->src, p, n) && !has(t->note, p, n)) return false;
        p += n;
    }
    return true;
}
static bool listed(const task_t *t) { return finding() ? match(t) : t->prio == s_tab; }

static void redraw(void)
{
    if (s_scr && s_list) s_keep_y = lv_obj_get_scroll_y(s_list);
    ui_show(s_scr ? UI_SCR_TASKS : UI_SCR_DASH, false);
}

static void on_tick(lv_event_t *e) { tk_toggle((int)(intptr_t)lv_event_get_user_data(e)); redraw(); }
static void on_tab(lv_event_t *e) { s_tab = (int)(intptr_t)lv_event_get_user_data(e); s_sel = 0; s_keep_y = -1; s_tile_y = 0; redraw(); if (s_scr) s_keep_y = -1; }
static void on_open(lv_event_t *e)
{
    const dash_data_t *d = data_get();
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (i >= 0 && i < d->n_tasks) { s_sel = d->tasks[i].key; s_tab = d->tasks[i].prio; }
    if (s_typing) { s_typing = false; s_keep_y = -1; ui_show(UI_SCR_TASKS, false); }      // picked from the search page
    else if (s_scr) redraw();
    else { s_keep_y = -1; find_reset(); ui_show(UI_SCR_TASKS, true); }
}
static void on_focus(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (i >= 0 && i < data_get()->n_tasks) focus_pick_task(data_get()->tasks[i].title, data_get()->tasks[i].area);
    ui_show(UI_SCR_FOCUS, true);
}
static void on_open_all(lv_event_t *e) { s_keep_y = -1; find_reset(); ui_show(UI_SCR_TASKS, true); }

// The circle to tick: a 52 px touch target around a ring, or a green check once done.
static void check(lv_obj_t *parent, const task_t *t, int index)
{
    lv_obj_t *hit = lv_obj_create(parent);
    lv_obj_remove_style_all(hit);
    lv_obj_set_size(hit, 52, 52);
    lv_obj_set_style_radius(hit, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(hit, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_remove_flag(hit, LV_OBJ_FLAG_SCROLLABLE);
    if (t->done) lv_obj_center(ui_text(hit, &font_icon_32, T_GOOD, IC_CIRCLE_CHECK));
    else {
        lv_obj_t *ring = lv_obj_create(hit);
        lv_obj_remove_style_all(ring);
        lv_obj_set_size(ring, 30, 30);
        lv_obj_set_style_radius(ring, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_border_width(ring, 2, 0);
        lv_obj_set_style_border_color(ring, t->urgent ? T_WARM : T_MUTED, 0);
        lv_obj_remove_flag(ring, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_center(ring);
    }
    ui_tappable(hit, on_tick, (void *)(intptr_t)index);
}

// One task: circle, title on up to two lines, then area and when it is due. `text_w` is the room for the title.
static lv_obj_t *task_row(lv_obj_t *parent, int index, bool selected, int text_w, bool with_prio)
{
    const task_t *t = &data_get()->tasks[index];
    lv_obj_t *r = ui_box(parent, LV_FLEX_FLOW_ROW, 10);
    lv_obj_set_size(r, lv_pct(100), 74);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_hor(r, 6, 0);
    lv_obj_set_style_radius(r, 16, 0);
    lv_obj_set_style_border_width(r, 1, 0);
    lv_obj_set_style_border_opa(r, selected ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_color(r, T_BRAND, 0);
    if (selected) { lv_obj_set_style_bg_color(r, T_PANEL_HI, 0); lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0); }
    check(r, t, index);
    lv_obj_t *col = ui_box(r, LV_FLEX_FLOW_COLUMN, 3);
    lv_obj_set_flex_grow(col, 1);
    const lv_font_t *font = &font_text_20;
    lv_obj_t *l = ui_text(col, font, t->done ? T_FAINT : T_INK, t->title);
    lv_obj_set_width(l, lv_pct(100));
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_point_t sz;
    lv_text_get_size(&sz, t->title, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    bool two = sz.x > text_w;
    lv_obj_set_height(l, lv_font_get_line_height(font) * (two ? 2 : 1));
    if (t->done) lv_obj_set_style_text_decor(l, LV_TEXT_DECOR_STRIKETHROUGH, 0);
    lv_obj_t *sub = ui_box(col, LV_FLEX_FLOW_ROW, 8);
    if (with_prio) { char p[8]; snprintf(p, sizeof(p), "P%d", t->prio); ui_text(sub, &font_mono_13, t->done ? T_FAINT : T_INK, p); }
    if (t->area[0]) ui_eyebrow(sub, t->done ? T_FAINT : T_BRAND, t->area);
    if (t->done) ui_text(sub, &font_mono_13, T_GOOD, t->wait && tk_can_write() ? "DONE \xC2\xB7 telling Slack" : "DONE");
    else if (t->due[0]) ui_text(sub, &font_mono_13, t->urgent ? T_WARM : T_FAINT, t->due);
    ui_tappable(r, on_open, (void *)(intptr_t)index);
    return r;
}

static void tabs(lv_obj_t *parent)
{
    lv_obj_t *row = ui_box(parent, LV_FLEX_FLOW_ROW, 8);
    lv_obj_set_width(row, lv_pct(100));
    for (int p = 1; p <= 4; p++) {
        char label[24];
        snprintf(label, sizeof(label), "P%d \xC2\xB7 %d", p, tk_open_count(p, NULL));
        lv_obj_t *pill = ui_pill_button(row, label, p == s_tab);
        lv_obj_set_style_pad_hor(pill, 16, 0);
        lv_obj_set_style_pad_ver(pill, 9, 0);
        ui_tappable(pill, on_tab, (void *)(intptr_t)p);
    }
}

// A thin bar on the right that shows where in the list you are.
static void scrollbar(lv_obj_t *list)
{
    lv_obj_set_scrollbar_mode(list, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_style_bg_color(list, T_LINE, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(list, LV_OPA_COVER, LV_PART_SCROLLBAR);
    lv_obj_set_style_width(list, 4, LV_PART_SCROLLBAR);
    lv_obj_set_style_radius(list, 2, LV_PART_SCROLLBAR);
}

// The line under the tile's list: how many tasks are still below the edge.
static void tile_more(void)
{
    if (!s_tile_list || !s_tile_more) return;
    int below = (lv_obj_get_scroll_bottom(s_tile_list) + 40) / 78;
    char t[48];
    if (below > 0) snprintf(t, sizeof(t), "+%d more \xC2\xB7 swipe up", below);
    else snprintf(t, sizeof(t), lv_obj_get_scroll_y(s_tile_list) > 0 ? "End of the list" : "");
    lv_label_set_text(s_tile_more, t);
}
static void on_tile_scroll(lv_event_t *e) { if (s_tile_list) s_tile_y = lv_obj_get_scroll_y(s_tile_list); tile_more(); }

void tasks_tile(lv_obj_t *c)
{
    const dash_data_t *d = data_get();
    s_scr = false;
    int urgent = 0, total = 0;
    for (int p = 1; p <= 4; p++) { int u; tk_open_count(p, &u); urgent += u; }
    for (int i = 0; i < d->n_tasks; i++) total += d->tasks[i].prio == s_tab;
    char meta[32] = "";
    if (urgent) snprintf(meta, sizeof(meta), "%d due today or overdue", urgent);
    ui_tappable(c, on_open_all, NULL);
    lv_obj_t *m = ui_card_header(c, IC_LIST, CHIP_WARM, "My tasks", meta[0] ? meta : NULL);
    if (m) lv_obj_set_style_text_color(m, T_WARM, 0);
    lv_obj_set_style_pad_row(c, 8, 0);
    tabs(c);
    int text_w;
    if (!total) {
        lv_obj_t *sp = ui_box(c, LV_FLEX_FLOW_ROW, 0);
        lv_obj_set_flex_grow(sp, 1);
        ui_text(c, &font_bold_24, T_INK, "Nothing in this list");
        sp = ui_box(c, LV_FLEX_FLOW_ROW, 0);
        lv_obj_set_flex_grow(sp, 1);
        return;
    }
    // The whole list, in a window that scrolls with a finger. A press that moves is a scroll, so it neither
    // opens a task nor the tile editor; holding a task still does nothing (the editor opens from the heading).
    lv_obj_t *list = ui_box(c, LV_FLEX_FLOW_COLUMN, 4);
    ui_track(&s_tile_list, list);
    lv_obj_set_width(list, lv_pct(100));
    lv_obj_set_flex_grow(list, 1);
    lv_obj_add_flag(list, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(list, LV_OBJ_FLAG_EVENT_BUBBLE | LV_OBJ_FLAG_SCROLL_ELASTIC);
    lv_obj_set_scroll_dir(list, LV_DIR_VER);
    scrollbar(list);
    lv_obj_update_layout(c);
    text_w = lv_obj_get_content_width(c) - 12 - 52 - 10 - 8;
    for (int i = 0; i < d->n_tasks; i++) if (d->tasks[i].prio == s_tab) task_row(list, i, false, text_w, false);
    lv_obj_t *l = ui_text(c, &font_mono_13, T_FAINT, "");
    ui_track(&s_tile_more, l);
    lv_obj_set_style_pad_left(l, 68, 0);
    lv_obj_update_layout(c);
    if (s_tile_y > 0) lv_obj_scroll_to_y(list, s_tile_y, LV_ANIM_OFF);
    lv_obj_add_event_cb(list, on_tile_scroll, LV_EVENT_SCROLL, NULL);
    tile_more();
}

// ---------------------------------------------------------------- the Tasks screen

static lv_obj_t *labelled(lv_obj_t *parent, const char *label, const char *text, const lv_font_t *font, lv_color_t color)
{
    lv_obj_t *e = ui_eyebrow(parent, T_FAINT, label);
    lv_obj_set_style_margin_top(e, 10, 0);
    return ui_wrap(parent, font, color, text);
}

static void detail(lv_obj_t *c, int index)
{
    const task_t *t = &data_get()->tasks[index];
    lv_obj_t *top = ui_box(c, LV_FLEX_FLOW_ROW, 10);
    lv_obj_set_width(top, lv_pct(100));
    lv_obj_set_flex_align(top, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    char p[8];
    snprintf(p, sizeof(p), "P%d", t->prio);
    ui_badge(top, p, T_BRAND, T_BRAND_SOFT);
    lv_obj_t *area = ui_eyebrow(top, T_MUTED, t->area);
    lv_obj_set_flex_grow(area, 1);
    if (t->done) ui_badge(top, "DONE", T_GOOD, T_GOOD_SOFT);
    else if (t->due[0]) ui_badge(top, t->due, t->urgent ? T_WARM : T_MUTED, t->urgent ? T_WARM_SOFT : T_PANEL_HI);

    lv_obj_t *title = ui_wrap(c, &font_title_32, t->done ? T_MUTED : T_INK, t->title);
    if (t->done) lv_obj_set_style_text_decor(title, LV_TEXT_DECOR_STRIKETHROUGH, 0);

    lv_obj_t *act = ui_box(c, LV_FLEX_FLOW_ROW, 14);
    lv_obj_set_width(act, lv_pct(100));
    lv_obj_set_flex_align(act, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_margin_top(act, 4, 0);
    lv_obj_t *b = ui_pill_button(act, t->done ? "Reopen" : "Mark done", !t->done);
    lv_obj_set_style_pad_hor(b, 34, 0);
    ui_tappable(b, on_tick, (void *)(intptr_t)index);
    if (!t->done) {
        lv_obj_t *f = ui_pill_button(act, "Focus on this", false);
        ui_tappable(f, on_focus, (void *)(intptr_t)index);
    }
    const char *state = !t->wait ? "" : !data_get()->tasks_live ? "Sample task: nothing is sent" :
                        tk_can_write() ? "Changed here. Slack is being updated." : "Changed on the display only.";
    lv_obj_t *st = ui_wrap(act, &font_text_16, T_FAINT, state);
    lv_obj_set_flex_grow(st, 1);

    if (t->who[0]) labelled(c, "With", t->who, &font_text_20, T_INK);
    if (t->note[0]) {
        char text[sizeof(t->note) + 8];
        snprintf(text, sizeof(text), "%s%s", t->note, strlen(t->note) >= sizeof(t->note) - 4 ? "\xE2\x80\xA6" : "");
        labelled(c, "Context", text, &font_text_20, T_INK);
    }
    if (t->src[0]) labelled(c, "From", t->src, &font_text_18, T_MUTED);
}

// ---------------------------------------------------------------- search

static void on_find(lv_event_t *e) { s_typing = true; ui_show(UI_SCR_TASKS, false); }
static void on_find_clear(lv_event_t *e) { bool t = s_typing; find_reset(); s_typing = t; s_sel = 0; s_keep_y = -1; ui_show(UI_SCR_TASKS, false); }
static void on_find_done(lv_event_t *e) { s_typing = false; s_sel = 0; s_keep_y = -1; ui_show(UI_SCR_TASKS, false); }

// The box the search words stand in. Returns the label inside it.
static lv_obj_t *find_field(lv_obj_t *parent, bool active, lv_obj_t **box_out)
{
    lv_obj_t *box = ui_box(parent, LV_FLEX_FLOW_ROW, 10);
    lv_obj_set_height(box, 52);
    lv_obj_set_flex_align(box, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_bg_color(box, T_BG, 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(box, 14, 0);
    lv_obj_set_style_border_color(box, active || finding() ? T_BRAND : T_LINE, 0);
    lv_obj_set_style_border_width(box, active ? 2 : 1, 0);
    lv_obj_set_style_pad_hor(box, 16, 0);
    ui_eyebrow(box, finding() || active ? T_BRAND : T_FAINT, "Search");
    lv_obj_t *l = ui_text(box, &font_text_20, T_FAINT, "");
    lv_obj_set_flex_grow(l, 1);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_height(l, lv_font_get_line_height(&font_text_20));
    if (box_out) *box_out = box;
    return l;
}

static void find_field_text(lv_obj_t *l, bool cursor)
{
    char t[72];
    if (s_due) snprintf(t, sizeof(t), "Due today or overdue");
    else if (s_q[0] || cursor) snprintf(t, sizeof(t), "%s%s", s_q, cursor ? "|" : "");
    else snprintf(t, sizeof(t), "all tasks, P1 to P4");
    lv_label_set_text(l, t);
    lv_obj_set_style_text_color(l, finding() || cursor ? T_INK : T_FAINT, 0);
}

static void on_pick(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    s_q[0] = 0;
    s_due = i < 0;
    if (i >= 0 && i < data_get()->n_tasks) strlcpy(s_q, data_get()->tasks[i].area, sizeof(s_q));
    on_find_done(e);
}

// What the search page shows under the field: quick picks while nothing is typed, then what matches.
static void find_fill(void *unused)
{
    if (!s_results || !s_field) return;
    const dash_data_t *d = data_get();
    find_field_text(s_field, true);
    lv_obj_clean(s_results);
    lv_obj_scroll_to_y(s_results, 0, LV_ANIM_OFF);
    lv_obj_update_layout(lv_obj_get_parent(s_results));
    int w = lv_obj_get_content_width(s_results), n = 0;
    if (!finding()) {
        lv_obj_t *e = ui_eyebrow(s_results, T_FAINT, "Or pick one");
        lv_obj_set_width(e, w);
        int due = 0;
        for (int p = 1; p <= 4; p++) { int u; tk_open_count(p, &u); due += u; }
        char label[48];
        if (due) {
            snprintf(label, sizeof(label), "Due today or overdue \xC2\xB7 %d", due);
            lv_obj_t *b = ui_pill_button(s_results, label, false);
            lv_obj_set_style_border_color(b, T_WARM, 0);
            ui_tappable(b, on_pick, (void *)(intptr_t)-1);
        }
        for (int i = 0, shown = 0; i < d->n_tasks && shown < 9; i++) {         // each area once, with its open tasks
            if (!d->tasks[i].area[0]) continue;
            int first = i, open = 0;
            for (int k = 0; k < d->n_tasks; k++) if (!strcmp(d->tasks[k].area, d->tasks[i].area)) { if (k < first) first = k; open += !d->tasks[k].done; }
            if (first != i || !open) continue;
            snprintf(label, sizeof(label), "%s \xC2\xB7 %d", d->tasks[i].area, open);
            ui_tappable(ui_pill_button(s_results, label, false), on_pick, (void *)(intptr_t)i);
            shown++;
        }
        return;
    }
    for (int i = 0; i < d->n_tasks; i++) n += match(&d->tasks[i]);
    char head[64];
    snprintf(head, sizeof(head), n == 1 ? "1 task found" : n ? "%d tasks found \xC2\xB7 tap one to open it" : "Nothing found \xC2\xB7 try a shorter word", n);
    lv_obj_set_width(ui_eyebrow(s_results, n ? T_BRAND : T_WARM, head), w);
    int rw = (w - 8) / 2;
    for (int i = 0; i < d->n_tasks; i++) if (match(&d->tasks[i])) lv_obj_set_width(task_row(s_results, i, false, rw - 12 - 52 - 10, true), rw);
}

static const char *const FIND_KEYS[] = { "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "\n", "q", "w", "e", "r", "t", "y", "u", "i", "o", "p", "\n",
                                         "a", "s", "d", "f", "g", "h", "j", "k", "l", "\n", "z", "x", "c", "v", "b", "n", "m", "Del", "\n", "Space", "" };

static void on_find_key(lv_event_t *e)
{
    lv_obj_t *m = lv_event_get_target(e);
    uint32_t id = lv_buttonmatrix_get_selected_button(m);
    const char *k = id == LV_BUTTONMATRIX_BUTTON_NONE ? NULL : lv_buttonmatrix_get_button_text(m, id);
    if (!k) return;
    int n = (int)strlen(s_q);
    if (s_due) { s_due = false; n = 0; s_q[0] = 0; }
    if (!strcmp(k, "Del")) { if (n) s_q[n - 1] = 0; }
    else if (!strcmp(k, "Space")) { if (n && s_q[n - 1] != ' ' && n < (int)sizeof(s_q) - 1) { s_q[n] = ' '; s_q[n + 1] = 0; } }
    else if (n < (int)sizeof(s_q) - 1) { s_q[n] = k[0]; s_q[n + 1] = 0; }
    lv_async_call(find_fill, NULL);              // not from inside the key's own event: the rows are rebuilt
}

// The search page: the field, what matches, and a keyboard. It looks through every priority at once.
static lv_obj_t *find_build(void)
{
    lv_obj_t *body;
    lv_obj_t *scr = ui_screen_new("Find a task", "Looks in the title, area, people, due date and notes of every task", &body);
    lv_obj_t *top = ui_card(body);
    lv_obj_set_width(top, lv_pct(100));
    lv_obj_set_flex_grow(top, 1);
    lv_obj_set_style_pad_all(top, 16, 0);
    lv_obj_t *row = ui_box(top, LV_FLEX_FLOW_ROW, 10);
    lv_obj_set_width(row, lv_pct(100));
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t *box;
    ui_track(&s_field, find_field(row, true, &box));
    lv_obj_set_flex_grow(box, 1);
    lv_obj_t *b = ui_pill_button(row, "Clear", false);
    lv_obj_set_style_pad_ver(b, 12, 0);
    ui_tappable(b, on_find_clear, NULL);
    b = ui_pill_button(row, "Show in list", true);
    lv_obj_set_style_pad_ver(b, 12, 0);
    ui_tappable(b, on_find_done, NULL);

    lv_obj_t *res = ui_box(top, LV_FLEX_FLOW_ROW_WRAP, 8);
    ui_track(&s_results, res);
    lv_obj_set_width(res, lv_pct(100));
    lv_obj_set_flex_grow(res, 1);
    lv_obj_add_flag(res, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(res, LV_DIR_VER);
    scrollbar(res);

    lv_obj_t *k = lv_buttonmatrix_create(body);
    lv_obj_remove_style_all(k);
    lv_obj_set_size(k, lv_pct(100), 300);
    lv_obj_set_style_pad_row(k, 8, 0);
    lv_obj_set_style_pad_column(k, 8, 0);
    lv_obj_set_style_text_font(k, &font_text_28, LV_PART_ITEMS);
    lv_obj_set_style_text_color(k, T_INK, LV_PART_ITEMS);
    lv_obj_set_style_bg_color(k, T_PANEL_HI, LV_PART_ITEMS);
    lv_obj_set_style_bg_opa(k, LV_OPA_COVER, LV_PART_ITEMS);
    lv_obj_set_style_radius(k, 14, LV_PART_ITEMS);
    lv_obj_set_style_bg_color(k, T_BRAND_SOFT, LV_PART_ITEMS | LV_STATE_PRESSED);
    lv_buttonmatrix_set_map(k, (const char **)FIND_KEYS);
    lv_buttonmatrix_set_button_width(k, 36, 2);              // Del
    lv_obj_add_event_cb(k, on_find_key, LV_EVENT_VALUE_CHANGED, NULL);
    find_fill(NULL);
    return scr;
}

lv_obj_t *tasks_build(void)
{
    const dash_data_t *d = data_get();
    s_scr = true;
    if (s_typing) return find_build();
    bool find = finding();
    int urgent, open = tk_open_count(s_tab, &urgent), sel = -1, first = -1, found = 0;
    for (int i = 0; find && i < d->n_tasks; i++) found += match(&d->tasks[i]);
    char sub[96];
    if (find && s_due) snprintf(sub, sizeof(sub), "%d due today or overdue \xC2\xB7 all priorities", found);
    else if (find) snprintf(sub, sizeof(sub), "%d found for \"%s\" \xC2\xB7 all priorities", found, s_q);
    else if (!d->tasks_live) snprintf(sub, sizeof(sub), "Sample tasks \xC2\xB7 Slack is not connected");
    else if (urgent) snprintf(sub, sizeof(sub), "%d open in P%d \xC2\xB7 %d due today or overdue", open, s_tab, urgent);
    else snprintf(sub, sizeof(sub), "%d open in P%d", open, s_tab);
    lv_obj_t *body;
    lv_obj_t *scr = ui_screen_new("Tasks", sub, &body);
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_ROW);

    lv_obj_t *left = ui_card(body);
    lv_obj_set_size(left, 520, lv_pct(100));
    lv_obj_set_style_pad_all(left, 16, 0);
    lv_obj_t *row = ui_box(left, LV_FLEX_FLOW_ROW, 8);
    lv_obj_set_width(row, lv_pct(100));
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t *box;
    find_field_text(find_field(row, false, &box), false);
    lv_obj_set_flex_grow(box, 1);
    ui_tappable(box, on_find, NULL);
    lv_obj_set_style_bg_color(box, T_BG, LV_STATE_PRESSED);
    if (find) {
        lv_obj_t *x = ui_pill_button(row, "Clear", false);
        lv_obj_set_style_pad_hor(x, 18, 0);
        lv_obj_set_style_pad_ver(x, 12, 0);
        ui_tappable(x, on_find_clear, NULL);
    } else tabs(left);
    lv_obj_t *list = ui_box(left, LV_FLEX_FLOW_COLUMN, 4);
    ui_track(&s_list, list);
    lv_obj_set_width(list, lv_pct(100));
    lv_obj_set_flex_grow(list, 1);
    lv_obj_add_flag(list, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(list, LV_DIR_VER);
    scrollbar(list);
    for (int i = 0; i < d->n_tasks; i++) {
        if (!listed(&d->tasks[i])) continue;
        if (d->tasks[i].key == s_sel) sel = i;
        if (first < 0 || (d->tasks[first].done && !d->tasks[i].done)) first = first < 0 || d->tasks[first].done ? i : first;
    }
    if (sel < 0) sel = first;
    for (int i = 0; i < d->n_tasks; i++) if (listed(&d->tasks[i])) task_row(list, i, i == sel, 520 - 32 - 12 - 52 - 10 - 8, find);
    if (s_keep_y > 0) { lv_obj_update_layout(list); lv_obj_scroll_to_y(list, s_keep_y, LV_ANIM_OFF); }
    s_keep_y = -1;

    lv_obj_t *right = ui_card(body);
    lv_obj_set_height(right, lv_pct(100));
    lv_obj_set_flex_grow(right, 1);
    lv_obj_set_style_pad_all(right, 28, 0);
    lv_obj_add_flag(right, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(right, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(right, LV_SCROLLBAR_MODE_OFF);
    if (sel >= 0) detail(right, sel);
    else ui_text(right, &font_bold_24, T_INK, find ? "Nothing found" : "Nothing in this list");
    return scr;
}

void preview_task_find(const char *q, bool due, bool typing) { strlcpy(s_q, q, sizeof(s_q)); s_due = due; s_typing = typing; s_sel = 0; }
void preview_task_tile_scroll(int y) { s_tile_y = y; }
void preview_tasks(int tab, int index) { s_tab = tab; s_sel = index >= 0 && index < data_get()->n_tasks ? data_get()->tasks[index].key : 0; }
