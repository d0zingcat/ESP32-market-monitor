#include "usage_client.h"

#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "market_parse.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_tls.h"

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
    if (ev->event_id == HTTP_EVENT_ON_DATA) {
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

static const char *path_from_url(const char *url)
{
    const char *p = strstr(url, "://");
    p = p ? p + 3 : url;
    p = strchr(p, '/');
    return p ? p : "/";
}

static bool host_from_https_url(const char *url, char *host, size_t host_len)
{
    const char *p = strstr(url, "https://");
    if (!p) return false;
    p += strlen("https://");
    const char *end = strpbrk(p, "/:");
    if (!end) end = p + strlen(p);
    size_t n = (size_t)(end - p);
    if (n == 0 || n >= host_len) return false;
    memcpy(host, p, n);
    host[n] = 0;
    return true;
}

static int parse_http_status(const char *headers)
{
    const char *sp = strchr(headers, ' ');
    return sp ? atoi(sp + 1) : 0;
}

static bool headers_are_chunked(const char *headers)
{
    const char *p = headers;
    while ((p = strcasestr(p, "transfer-encoding:")) != NULL) {
        const char *eol = strstr(p, "\r\n");
        const char *chunked = strcasestr(p, "chunked");
        if (chunked && (!eol || chunked < eol)) return true;
        p += strlen("transfer-encoding:");
    }
    return false;
}

static esp_err_t dechunk_in_place(char *body, int body_len, int *out_len)
{
    char *src = body;
    char *dst = body;
    char *end = body + body_len;

    while (src < end) {
        char *line_end = strstr(src, "\r\n");
        if (!line_end) return ESP_ERR_INVALID_RESPONSE;
        *line_end = 0;
        int chunk_len = (int) strtol(src, NULL, 16);
        src = line_end + 2;
        if (chunk_len == 0) {
            *dst = 0;
            *out_len = (int)(dst - body);
            return ESP_OK;
        }
        if (chunk_len < 0 || src + chunk_len + 2 > end) return ESP_ERR_INVALID_RESPONSE;
        memmove(dst, src, (size_t)chunk_len);
        dst += chunk_len;
        src += chunk_len;
        if (src + 2 > end || src[0] != '\r' || src[1] != '\n') return ESP_ERR_INVALID_RESPONSE;
        src += 2;
    }
    return ESP_ERR_INVALID_RESPONSE;
}

static esp_err_t fetch_https_ipv4(const char *url, const char *token, const char *host_header, char *buf, int cap, int *out_len)
{
    char host[96];
    if (!host_from_https_url(url, host, sizeof(host))) return ESP_ERR_INVALID_ARG;
    const char *path = path_from_url(url);

    esp_tls_cfg_t cfg = {
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 15000,
        .addr_family = ESP_TLS_AF_INET,
    };
    esp_tls_t *tls = esp_tls_init();
    if (!tls) return ESP_ERR_NO_MEM;

    int ok = esp_tls_conn_http_new_sync(url, &cfg, tls);
    if (ok != 1) {
        ESP_LOGW(TAG, "TLS connect failed for %s", host);
        esp_tls_conn_destroy(tls);
        return ESP_FAIL;
    }

    char req[320];
    int req_len = snprintf(req, sizeof(req),
        "GET %s HTTP/1.1\r\n"
        "Host: %s\r\n"
        "User-Agent: rlcd-market-monitor/0.1\r\n"
        "Accept: application/json\r\n"
        "%s%s%s"
        "Connection: close\r\n\r\n",
        path,
        (host_header && host_header[0]) ? host_header : host,
        (token && token[0]) ? "X-RLCD-Token: " : "",
        (token && token[0]) ? token : "",
        (token && token[0]) ? "\r\n" : "");
    if (req_len <= 0 || req_len >= (int)sizeof(req)) {
        esp_tls_conn_destroy(tls);
        return ESP_ERR_INVALID_SIZE;
    }

    int sent = 0;
    while (sent < req_len) {
        ssize_t n = esp_tls_conn_write(tls, req + sent, (size_t)(req_len - sent));
        if (n > 0) sent += (int)n;
        else if (n != ESP_TLS_ERR_SSL_WANT_READ && n != ESP_TLS_ERR_SSL_WANT_WRITE) {
            esp_tls_conn_destroy(tls);
            return ESP_FAIL;
        }
    }

    int len = 0;
    while (len < cap - 1) {
        ssize_t n = esp_tls_conn_read(tls, buf + len, (size_t)(cap - 1 - len));
        if (n > 0) {
            len += (int)n;
            continue;
        }
        if (n == 0) break;
        if (n == ESP_TLS_ERR_SSL_WANT_READ || n == ESP_TLS_ERR_SSL_WANT_WRITE) continue;
        esp_tls_conn_destroy(tls);
        return ESP_FAIL;
    }
    esp_tls_conn_destroy(tls);

    if (len >= cap - 1) return ESP_ERR_NO_MEM;
    buf[len] = 0;

    char *body = strstr(buf, "\r\n\r\n");
    if (!body) return ESP_ERR_INVALID_RESPONSE;
    *body = 0;
    body += 4;

    int status = parse_http_status(buf);
    if (status / 100 != 2) {
        ESP_LOGW(TAG, "HTTPS status=%d", status);
        return ESP_FAIL;
    }

    int body_len = len - (int)(body - buf);
    if (headers_are_chunked(buf)) {
        esp_err_t err = dechunk_in_place(body, body_len, &body_len);
        if (err != ESP_OK) return err;
        memmove(buf, body, (size_t)body_len + 1);
    } else {
        memmove(buf, body, (size_t)body_len);
        buf[body_len] = 0;
    }
    *out_len = body_len;
    return ESP_OK;
}

static esp_err_t fetch_http_client(const char *url, const char *token, const char *host_header, char *buf, int cap, int *out_len)
{
    resp_t r = { .buf = buf, .len = 0, .cap = cap, .overflow = false };

    esp_http_client_config_t cfg = {
        .url           = url,
        .event_handler = http_evt,
        .user_data     = &r,
        .timeout_ms    = 15000,
    };
    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (token && token[0]) {
        esp_http_client_set_header(client, "X-RLCD-Token", token);
    }
    if (host_header && host_header[0]) {
        esp_http_client_set_header(client, "Host", host_header);
    }
    esp_err_t err  = esp_http_client_perform(client);
    int       code = esp_http_client_get_status_code(client);
    esp_http_client_cleanup(client);
    ESP_LOGI(TAG, "GET %s -> err=%s status=%d bytes=%d overflow=%d",
             url, esp_err_to_name(err), code, r.len, r.overflow);

    if (err != ESP_OK || r.overflow || code / 100 != 2) {
        ESP_LOGW(TAG, "GET failed err=%s status=%d overflow=%d", esp_err_to_name(err), code, r.overflow);
        return ESP_FAIL;
    }
    *out_len = r.len;
    return ESP_OK;
}

esp_err_t usage_client_fetch(const char *url, const char *token, const char *host_header, market_report_t *out)
{
    memset(out, 0, sizeof(*out));

    char *buf = (char *) malloc(MAX_RESP_BYTES);
    if (!buf) return ESP_ERR_NO_MEM;

    int body_len = 0;
    esp_err_t err = strncmp(url, "https://", 8) == 0
        ? fetch_https_ipv4(url, token, host_header, buf, MAX_RESP_BYTES, &body_len)
        : fetch_http_client(url, token, host_header, buf, MAX_RESP_BYTES, &body_len);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "fetch failed: %s", esp_err_to_name(err));
        free(buf);
        return err;
    }

    esp_err_t parse_err = market_parse_json(buf, (size_t)body_len, out);
    free(buf);
    return parse_err;
}
