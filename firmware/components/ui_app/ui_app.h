#pragma once
#ifdef __cplusplus
extern "C" {
#endif

#include "market_parse.h"

void ui_app_init(void);
void ui_app_set_page(int page, const market_report_t *r); // carousel page 0-2 (hold lock)
void ui_app_set_weather(const market_report_t *r);
void ui_app_set_env(float temp_c, float humidity, bool ok);
void ui_app_set_time(const char *hm);
void ui_app_mark_stale(void);

#ifdef __cplusplus
}
#endif
