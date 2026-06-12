#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

typedef struct {
    char   symbol[16];
    char   name[24];
    double price;
    double change;
    double change_percent;
    double open;
    double high;
    double low;
    double volume;
    double turnover;
    char   currency[8];
    char   source[16];
    bool   market_open;
    bool   valid;
} market_quote_t;

typedef struct {
    double  temp_c;
    int32_t code;
    char    condition[16];
    char    icon[10];
    char    city[16];
    bool    valid;
} market_weather_t;

typedef struct {
    char             updated_at[32];
    market_quote_t   btc;
    market_quote_t   eth;
    market_quote_t   shanghai;
    market_quote_t   csi2000;
    market_quote_t   sp500;
    market_quote_t   ndx;
    market_weather_t weather;
    bool             stale;
} market_report_t;

esp_err_t market_parse_json(const char *json, size_t len, market_report_t *out);

#ifdef __cplusplus
}
#endif
