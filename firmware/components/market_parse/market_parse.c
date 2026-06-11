#include "market_parse.h"

#include <string.h>

#include "cJSON.h"
#include "esp_log.h"

static const char *TAG = "market_parse";

static double num(const cJSON *o, const char *key)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, key);
    return cJSON_IsNumber(v) ? v->valuedouble : 0.0;
}

static bool boolean(const cJSON *o, const char *key)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, key);
    return cJSON_IsTrue(v);
}

static void str_field(const cJSON *o, const char *key, char *dst, size_t n)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, key);
    if (cJSON_IsString(v)) {
        strncpy(dst, v->valuestring, n - 1);
    }
}

static void parse_quote(const cJSON *o, market_quote_t *out)
{
    if (!cJSON_IsObject(o)) return;
    out->valid = true;
    str_field(o, "symbol", out->symbol, sizeof(out->symbol));
    str_field(o, "name", out->name, sizeof(out->name));
    str_field(o, "currency", out->currency, sizeof(out->currency));
    str_field(o, "source", out->source, sizeof(out->source));
    out->price = num(o, "price");
    out->change = num(o, "change");
    out->change_percent = num(o, "change_percent");
    out->open = num(o, "open");
    out->high = num(o, "high");
    out->low = num(o, "low");
    out->volume = num(o, "volume");
    out->turnover = num(o, "turnover");
    out->market_open = boolean(o, "market_open");
}

esp_err_t market_parse_json(const char *json, size_t len, market_report_t *out)
{
    memset(out, 0, sizeof(*out));

    cJSON *root = cJSON_ParseWithLength(json, len);
    if (!root) return ESP_ERR_INVALID_RESPONSE;

    str_field(root, "updated_at", out->updated_at, sizeof(out->updated_at));
    out->stale = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root, "stale"));
    parse_quote(cJSON_GetObjectItemCaseSensitive(root, "btc"),      &out->btc);
    parse_quote(cJSON_GetObjectItemCaseSensitive(root, "eth"),      &out->eth);
    parse_quote(cJSON_GetObjectItemCaseSensitive(root, "shanghai"), &out->shanghai);
    parse_quote(cJSON_GetObjectItemCaseSensitive(root, "csi2000"),  &out->csi2000);
    parse_quote(cJSON_GetObjectItemCaseSensitive(root, "sp500"),    &out->sp500);
    parse_quote(cJSON_GetObjectItemCaseSensitive(root, "ndx"),      &out->ndx);

    const cJSON *w = cJSON_GetObjectItemCaseSensitive(root, "weather");
    if (cJSON_IsObject(w)) {
        out->weather.temp_c = num(w, "temp_c");
        str_field(w, "condition", out->weather.condition, sizeof(out->weather.condition));
        str_field(w, "icon", out->weather.icon, sizeof(out->weather.icon));
        str_field(w, "city", out->weather.city, sizeof(out->weather.city));
        out->weather.valid = cJSON_IsNumber(cJSON_GetObjectItemCaseSensitive(w, "temp_c"));
    }

    cJSON_Delete(root);
    ESP_LOGI(TAG, "parsed btc=%.2f sh=%.2f weather=%d",
             out->btc.price, out->shanghai.price, out->weather.valid);
    return (out->btc.valid && out->shanghai.valid) ? ESP_OK : ESP_ERR_INVALID_RESPONSE;
}
