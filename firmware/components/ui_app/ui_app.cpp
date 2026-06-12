#include "ui_app.h"
#include "icons.h"
#include "lvgl.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

LV_FONT_DECLARE(font_amt14);
LV_FONT_DECLARE(font_bal28);

#define INK   lv_color_black()
#define WHITE lv_color_white()

// Top bar
static lv_obj_t *lbl_time, *lbl_indoor, *img_wx, *lbl_wx_temp, *lbl_wx_city;

// Left panel — dynamic labels
static lv_obj_t *lbl_left_hdr;
static lv_obj_t *left_price, *left_change;
static lv_obj_t *lbl_left_r1, *left_r1_val;
static lv_obj_t *lbl_left_r2, *left_r2_val;
static lv_obj_t *lbl_left_r3, *left_r3_val;
static lv_obj_t *left_status;

// Right panel — dynamic labels
static lv_obj_t *lbl_right_hdr;
static lv_obj_t *right_price, *right_change;
static lv_obj_t *right_r1_val, *right_r2_val, *right_r3_val;
static lv_obj_t *right_extra, *right_status;

// Page indicator
static lv_obj_t *lbl_page;

static bool have_data;

static lv_obj_t *mklabel(lv_obj_t *p, int x, int y, const lv_font_t *f, const char *t)
{
    lv_obj_t *l = lv_label_create(p);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, INK, 0);
    lv_obj_set_pos(l, x, y);
    lv_label_set_text(l, t);
    return l;
}

static lv_obj_t *mkalign(lv_obj_t *p, int x, int y, int w, lv_text_align_t a,
                         const lv_font_t *f, const char *t)
{
    lv_obj_t *l = lv_label_create(p);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, INK, 0);
    lv_obj_set_width(l, w);
    lv_obj_set_style_text_align(l, a, 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_CLIP);
    lv_obj_set_pos(l, x, y);
    lv_label_set_text(l, t);
    return l;
}

static void mkdiv(lv_obj_t *p, int x, int y, int w, int h)
{
    lv_obj_t *d = lv_obj_create(p);
    lv_obj_remove_style_all(d);
    lv_obj_set_pos(d, x, y);
    lv_obj_set_size(d, w, h);
    lv_obj_set_style_bg_color(d, INK, 0);
    lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
}

static lv_obj_t *mkicon(lv_obj_t *p, int x, int y, const lv_image_dsc_t *src)
{
    lv_obj_t *im = lv_image_create(p);
    lv_image_set_src(im, src);
    lv_obj_set_pos(im, x, y);
    lv_obj_set_style_image_recolor(im, INK, 0);
    lv_obj_set_style_image_recolor_opa(im, LV_OPA_COVER, 0);
    return im;
}

static const lv_image_dsc_t *wx_icon(const char *key)
{
    if (!strcmp(key, "clear"))  return &icon_wx_clear;
    if (!strcmp(key, "partly")) return &icon_wx_partly;
    if (!strcmp(key, "rain"))   return &icon_wx_rain;
    if (!strcmp(key, "snow"))   return &icon_wx_snow;
    if (!strcmp(key, "fog"))    return &icon_wx_fog;
    return &icon_wx_cloud;
}

static void fmt_num(char *o, size_t n, double v, int decimals)
{
    if (fabs(v) >= 1000000000.0) snprintf(o, n, "%.*fB", decimals, v / 1000000000.0);
    else if (fabs(v) >= 1000000.0) snprintf(o, n, "%.*fM", decimals, v / 1000000.0);
    else if (fabs(v) >= 1000.0) snprintf(o, n, "%.*fk", decimals, v / 1000.0);
    else snprintf(o, n, "%.*f", decimals, v);
}

static void set_change(lv_obj_t *label, double change, double pct)
{
    char b[40];
    snprintf(b, sizeof(b), "%+.2f  %+.2f%%", change, pct);
    lv_label_set_text(label, b);
}

void ui_app_init(void)
{
    lv_obj_t *s = lv_screen_active();
    lv_obj_set_style_bg_color(s, WHITE, 0);
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, 0);

    // Top bar
    lbl_time    = mklabel(s, 10, 4, &lv_font_montserrat_28, "--:--");
    lbl_indoor  = mklabel(s, 12, 44, &lv_font_montserrat_14, "IN --.-C  --%RH");
    img_wx      = mkicon(s, 280, 8, &icon_wx_cloud);
    lbl_wx_temp = mkalign(s, 308, 10, 80, LV_TEXT_ALIGN_RIGHT, &lv_font_montserrat_20, "--C");
    lbl_wx_city = mkalign(s, 208, 44, 180, LV_TEXT_ALIGN_RIGHT, &lv_font_montserrat_14, "SHANGHAI");
    mkdiv(s, 10, 66, 380, 2);
    mkdiv(s, 200, 74, 2, 214);

    // Left panel
    lbl_left_hdr = mklabel(s, 12, 76, &lv_font_montserrat_20, "BTC / USDT");
    left_price   = mkalign(s, 12, 108, 178, LV_TEXT_ALIGN_RIGHT, &font_bal28, "--");
    left_change  = mkalign(s, 12, 144, 178, LV_TEXT_ALIGN_RIGHT, &font_amt14, "--");
    mkdiv(s, 12, 170, 178, 1);
    lbl_left_r1  = mklabel(s, 12, 184, &lv_font_montserrat_14, "HIGH");
    left_r1_val  = mkalign(s, 76, 184, 114, LV_TEXT_ALIGN_RIGHT, &font_amt14, "--");
    lbl_left_r2  = mklabel(s, 12, 210, &lv_font_montserrat_14, "LOW");
    left_r2_val  = mkalign(s, 76, 210, 114, LV_TEXT_ALIGN_RIGHT, &font_amt14, "--");
    lbl_left_r3  = mklabel(s, 12, 236, &lv_font_montserrat_14, "VOL");
    left_r3_val  = mkalign(s, 76, 236, 114, LV_TEXT_ALIGN_RIGHT, &font_amt14, "--");
    left_status  = mkalign(s, 12, 264, 178, LV_TEXT_ALIGN_RIGHT, &lv_font_montserrat_14, "waiting");

    // Right panel
    lbl_right_hdr = mklabel(s, 212, 76, &lv_font_montserrat_20, "SH INDEX");
    right_price   = mkalign(s, 212, 108, 176, LV_TEXT_ALIGN_RIGHT, &font_bal28, "--");
    right_change  = mkalign(s, 212, 144, 176, LV_TEXT_ALIGN_RIGHT, &font_amt14, "--");
    mkdiv(s, 212, 170, 176, 1);
    mklabel(s, 212, 184, &lv_font_montserrat_14, "OPEN");
    right_r1_val  = mkalign(s, 280, 184, 108, LV_TEXT_ALIGN_RIGHT, &font_amt14, "--");
    mklabel(s, 212, 210, &lv_font_montserrat_14, "HIGH");
    right_r2_val  = mkalign(s, 280, 210, 108, LV_TEXT_ALIGN_RIGHT, &font_amt14, "--");
    mklabel(s, 212, 236, &lv_font_montserrat_14, "LOW");
    right_r3_val  = mkalign(s, 280, 236, 108, LV_TEXT_ALIGN_RIGHT, &font_amt14, "--");
    right_extra   = mkalign(s, 212, 264, 104, LV_TEXT_ALIGN_LEFT, &lv_font_montserrat_14, "--");
    right_status  = mkalign(s, 318, 264, 70, LV_TEXT_ALIGN_RIGHT, &lv_font_montserrat_14, "WAIT");

    // Page indicator — bottom center
    lbl_page = mkalign(s, 168, 284, 64, LV_TEXT_ALIGN_CENTER, &lv_font_montserrat_14, "");

    have_data = false;
}

void ui_app_set_page(int page, const market_report_t *r)
{
    if (!r) return;
    have_data = true;
    char b[32];

    const market_quote_t *left = NULL;
    const market_quote_t *right = NULL;
    bool left_is_index = false;

    switch (page) {
        case 0:
            left = &r->btc;   right = &r->shanghai;
            lv_label_set_text(lbl_left_hdr,  "BTC / USDT");
            lv_label_set_text(lbl_right_hdr, "SH INDEX");
            lv_label_set_text(lbl_left_r1, "HIGH");
            lv_label_set_text(lbl_left_r2, "LOW");
            lv_label_set_text(lbl_left_r3, "VOL");
            break;
        case 1:
            left = &r->eth;   right = &r->csi2000;
            lv_label_set_text(lbl_left_hdr,  "ETH / USDT");
            lv_label_set_text(lbl_right_hdr, "CSI 2000");
            lv_label_set_text(lbl_left_r1, "HIGH");
            lv_label_set_text(lbl_left_r2, "LOW");
            lv_label_set_text(lbl_left_r3, "VOL");
            break;
        case 2:
        default:
            left = &r->sp500; right = &r->ndx;
            lv_label_set_text(lbl_left_hdr,  "S&P 500");
            lv_label_set_text(lbl_right_hdr, "NASDAQ 100");
            lv_label_set_text(lbl_left_r1, "OPEN");
            lv_label_set_text(lbl_left_r2, "HIGH");
            lv_label_set_text(lbl_left_r3, "LOW");
            left_is_index = true;
            break;
    }

    snprintf(b, sizeof(b), "%d / 3", page + 1);
    lv_label_set_text(lbl_page, b);

    if (left && left->valid) {
        bool use_dec = (left->price < 10000.0);
        const char *pfmt = use_dec ? "%.2f" : "%.0f";
        snprintf(b, sizeof(b), pfmt, left->price);
        lv_label_set_text(left_price, b);
        set_change(left_change, left->change, left->change_percent);

        if (left_is_index) {
            snprintf(b, sizeof(b), "%.2f", left->open);  lv_label_set_text(left_r1_val, b);
            snprintf(b, sizeof(b), "%.2f", left->high);  lv_label_set_text(left_r2_val, b);
            snprintf(b, sizeof(b), "%.2f", left->low);   lv_label_set_text(left_r3_val, b);
            lv_label_set_text(left_status, left->market_open ? "OPEN" : "CLOSE");
        } else {
            snprintf(b, sizeof(b), pfmt, left->high); lv_label_set_text(left_r1_val, b);
            snprintf(b, sizeof(b), pfmt, left->low);  lv_label_set_text(left_r2_val, b);
            fmt_num(b, sizeof(b), left->volume, 1);   lv_label_set_text(left_r3_val, b);
            lv_label_set_text(left_status, left->source[0] ? left->source : "--");
        }
    }

    if (right && right->valid) {
        snprintf(b, sizeof(b), "%.2f", right->price);
        lv_label_set_text(right_price, b);
        set_change(right_change, right->change, right->change_percent);
        snprintf(b, sizeof(b), "%.2f", right->open);  lv_label_set_text(right_r1_val, b);
        snprintf(b, sizeof(b), "%.2f", right->high);  lv_label_set_text(right_r2_val, b);
        snprintf(b, sizeof(b), "%.2f", right->low);   lv_label_set_text(right_r3_val, b);
        if (page < 2) {
            fmt_num(b, sizeof(b), right->turnover, 1);
            lv_label_set_text(right_extra, b);
        } else {
            lv_label_set_text(right_extra, right->source[0] ? right->source : "--");
        }
        lv_label_set_text(right_status, right->market_open ? "OPEN" : "CLOSE");
    }
}

void ui_app_set_env(float temp_c, float humidity, bool ok)
{
    char b[40];
    if (ok) snprintf(b, sizeof(b), "IN %.1fC  %.0f%%RH", temp_c, humidity);
    else    snprintf(b, sizeof(b), "IN --");
    lv_label_set_text(lbl_indoor, b);
}

void ui_app_set_time(const char *hm)
{
    if (lbl_time) lv_label_set_text(lbl_time, hm);
}

void ui_app_mark_stale(void)
{
    if (!have_data) {
        lv_label_set_text(left_status, "bridge offline");
        lv_label_set_text(right_status, "STALE");
    }
}

// Keep for compatibility (called with page=0 on first successful fetch in old callers)
void ui_app_update(const market_report_t *r)
{
    ui_app_set_page(0, r);
}

void ui_app_set_weather(const market_report_t *r)
{
    if (!r || !r->weather.valid) return;
    char b[40];
    lv_image_set_src(img_wx, wx_icon(r->weather.icon));
    snprintf(b, sizeof(b), "%.0fC", r->weather.temp_c);
    lv_label_set_text(lbl_wx_temp, b);
    snprintf(b, sizeof(b), "%-8s  %s", r->weather.city, r->weather.condition);
    lv_label_set_text(lbl_wx_city, b);
}
