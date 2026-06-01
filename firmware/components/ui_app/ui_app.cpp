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

static lv_obj_t *lbl_time, *lbl_indoor, *img_wx, *lbl_wx_temp, *lbl_wx_city;
static lv_obj_t *btc_price, *btc_change, *btc_hi, *btc_lo, *btc_vol, *btc_src;
static lv_obj_t *sh_price, *sh_change, *sh_open, *sh_hi, *sh_lo, *sh_turnover, *sh_status;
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

    lbl_time    = mklabel(s, 10, 4, &lv_font_montserrat_28, "--:--");
    lbl_indoor  = mklabel(s, 12, 44, &lv_font_montserrat_14, "IN --.-C  --%RH");
    img_wx      = mkicon(s, 280, 8, &icon_wx_cloud);
    lbl_wx_temp = mkalign(s, 308, 10, 80, LV_TEXT_ALIGN_RIGHT, &lv_font_montserrat_20, "--C");
    lbl_wx_city = mkalign(s, 208, 44, 180, LV_TEXT_ALIGN_RIGHT, &lv_font_montserrat_14, "SHENZHEN");
    mkdiv(s, 10, 66, 380, 2);
    mkdiv(s, 200, 74, 2, 214);

    mklabel(s, 12, 76, &lv_font_montserrat_20, "BTC / USDT");
    btc_price  = mkalign(s, 12, 108, 178, LV_TEXT_ALIGN_RIGHT, &font_bal28, "--");
    btc_change = mkalign(s, 12, 144, 178, LV_TEXT_ALIGN_RIGHT, &font_amt14, "--");
    mkdiv(s, 12, 170, 178, 1);
    mklabel(s, 12, 184, &lv_font_montserrat_14, "HIGH");
    btc_hi = mkalign(s, 76, 184, 114, LV_TEXT_ALIGN_RIGHT, &font_amt14, "--");
    mklabel(s, 12, 210, &lv_font_montserrat_14, "LOW");
    btc_lo = mkalign(s, 76, 210, 114, LV_TEXT_ALIGN_RIGHT, &font_amt14, "--");
    mklabel(s, 12, 236, &lv_font_montserrat_14, "VOL");
    btc_vol = mkalign(s, 76, 236, 114, LV_TEXT_ALIGN_RIGHT, &font_amt14, "--");
    btc_src = mkalign(s, 12, 264, 178, LV_TEXT_ALIGN_RIGHT, &lv_font_montserrat_14, "waiting");

    mklabel(s, 212, 76, &lv_font_montserrat_20, "SH INDEX");
    sh_price  = mkalign(s, 212, 108, 176, LV_TEXT_ALIGN_RIGHT, &font_bal28, "--");
    sh_change = mkalign(s, 212, 144, 176, LV_TEXT_ALIGN_RIGHT, &font_amt14, "--");
    mkdiv(s, 212, 170, 176, 1);
    mklabel(s, 212, 184, &lv_font_montserrat_14, "OPEN");
    sh_open = mkalign(s, 280, 184, 108, LV_TEXT_ALIGN_RIGHT, &font_amt14, "--");
    mklabel(s, 212, 210, &lv_font_montserrat_14, "HIGH");
    sh_hi = mkalign(s, 280, 210, 108, LV_TEXT_ALIGN_RIGHT, &font_amt14, "--");
    mklabel(s, 212, 236, &lv_font_montserrat_14, "LOW");
    sh_lo = mkalign(s, 280, 236, 108, LV_TEXT_ALIGN_RIGHT, &font_amt14, "--");
    sh_turnover = mkalign(s, 212, 264, 104, LV_TEXT_ALIGN_LEFT, &lv_font_montserrat_14, "--");
    sh_status   = mkalign(s, 318, 264, 70, LV_TEXT_ALIGN_RIGHT, &lv_font_montserrat_14, "WAIT");

    have_data = false;
}

void ui_app_update(const market_report_t *r)
{
    if (!r) return;
    have_data = true;
    char b[32];

    if (r->btc.valid) {
        snprintf(b, sizeof(b), "%.0f", r->btc.price);
        lv_label_set_text(btc_price, b);
        set_change(btc_change, r->btc.change, r->btc.change_percent);
        snprintf(b, sizeof(b), "%.0f", r->btc.high); lv_label_set_text(btc_hi, b);
        snprintf(b, sizeof(b), "%.0f", r->btc.low);  lv_label_set_text(btc_lo, b);
        fmt_num(b, sizeof(b), r->btc.volume, 1);     lv_label_set_text(btc_vol, b);
        snprintf(b, sizeof(b), "%s", r->btc.source[0] ? r->btc.source : "market");
        lv_label_set_text(btc_src, b);
    }

    if (r->shanghai.valid) {
        snprintf(b, sizeof(b), "%.2f", r->shanghai.price);
        lv_label_set_text(sh_price, b);
        set_change(sh_change, r->shanghai.change, r->shanghai.change_percent);
        snprintf(b, sizeof(b), "%.2f", r->shanghai.open); lv_label_set_text(sh_open, b);
        snprintf(b, sizeof(b), "%.2f", r->shanghai.high); lv_label_set_text(sh_hi, b);
        snprintf(b, sizeof(b), "%.2f", r->shanghai.low);  lv_label_set_text(sh_lo, b);
        fmt_num(b, sizeof(b), r->shanghai.turnover, 1);   lv_label_set_text(sh_turnover, b);
        lv_label_set_text(sh_status, r->shanghai.market_open ? "OPEN" : "CLOSE");
    }

    if (r->weather.valid) {
        lv_image_set_src(img_wx, wx_icon(r->weather.icon));
        snprintf(b, sizeof(b), "%.0fC", r->weather.temp_c);
        lv_label_set_text(lbl_wx_temp, b);
        char c[40];
        snprintf(c, sizeof(c), "%-8s  %s", r->weather.city, r->weather.condition);
        lv_label_set_text(lbl_wx_city, c);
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
        lv_label_set_text(btc_src, "bridge offline");
        lv_label_set_text(sh_status, "STALE");
    }
}
