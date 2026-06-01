#include "usage_client.h"

#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"

static const char *TAG = "market_client";

#define MAX_RESP_BYTES (8 * 1024)

typedef struct {
    char *buf;
    int   len;
    int   cap;
    bool  overflow;
} resp_t;

static esp_err_t http_evt(esp_http_client_event_t *ev)
{
    if (ev->event_id == HTTP_EVENT_ON_DATA && !esp_http_client_is_chunked_response(ev->client)) {
        resp_t *r = (resp_t *) ev->user_data;
        if (r->len + ev->data_len >= r->cap) {
            r->overflow = true;
            return ESP_FAIL;
        }
        memcpy(r->buf + r->len, ev->data, ev->data_len);
        r->len += ev->data_len;
        r->buf[r->len] = 0;
    }
    return ESP_OK;
}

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

esp_err_t usage_client_fetch(const char *url, const char *token, market_report_t *out)
{
    memset(out, 0, sizeof(*out));

    char *buf = (char *) malloc(MAX_RESP_BYTES);
    if (!buf) return ESP_ERR_NO_MEM;
    resp_t r = { .buf = buf, .len = 0, .cap = MAX_RESP_BYTES, .overflow = false };

    esp_http_client_config_t cfg = {
        .url           = url,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .event_handler = http_evt,
        .user_data     = &r,
        .timeout_ms    = 15000,
    };
    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (token && token[0]) {
        esp_http_client_set_header(client, "X-RLCD-Token", token);
    }
    esp_err_t err  = esp_http_client_perform(client);
    int       code = esp_http_client_get_status_code(client);
    esp_http_client_cleanup(client);

    if (err != ESP_OK || r.overflow || code / 100 != 2) {
        ESP_LOGW(TAG, "GET failed err=%s status=%d overflow=%d", esp_err_to_name(err), code, r.overflow);
        free(buf);
        return ESP_FAIL;
    }

    cJSON *root = cJSON_Parse(buf);
    free(buf);
    if (!root) return ESP_ERR_INVALID_RESPONSE;

    str_field(root, "updated_at", out->updated_at, sizeof(out->updated_at));
    out->stale = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root, "stale"));
    parse_quote(cJSON_GetObjectItemCaseSensitive(root, "btc"), &out->btc);
    parse_quote(cJSON_GetObjectItemCaseSensitive(root, "shanghai"), &out->shanghai);

    const cJSON *w = cJSON_GetObjectItemCaseSensitive(root, "weather");
    if (cJSON_IsObject(w)) {
        out->weather.temp_c = num(w, "temp_c");
        str_field(w, "condition", out->weather.condition, sizeof(out->weather.condition));
        str_field(w, "icon", out->weather.icon, sizeof(out->weather.icon));
        str_field(w, "city", out->weather.city, sizeof(out->weather.city));
        out->weather.valid = cJSON_IsNumber(cJSON_GetObjectItemCaseSensitive(w, "temp_c"));
    }

    cJSON_Delete(root);
    return (out->btc.valid && out->shanghai.valid) ? ESP_OK : ESP_ERR_INVALID_RESPONSE;
}
