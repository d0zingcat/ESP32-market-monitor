#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include "market_parse.h"
#include "esp_err.h"

esp_err_t usage_client_fetch(const char *url, const char *token, const char *host_header, market_report_t *out);

#ifdef __cplusplus
}
#endif
