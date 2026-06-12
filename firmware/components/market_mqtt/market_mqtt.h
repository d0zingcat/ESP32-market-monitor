#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stddef.h>

#include "esp_err.h"
#include "market_parse.h"

typedef struct {
    const char *uri;
    const char *username;
    const char *password;
    const char *topic;
    const char *wake_topic;
    const char *ca_cert_pem;
} market_mqtt_cfg_t;

typedef void (*market_mqtt_report_cb_t)(const market_report_t *report, void *user_data);
typedef void (*market_mqtt_wake_cb_t)(const char *payload, size_t len, void *user_data);

esp_err_t market_mqtt_start(const market_mqtt_cfg_t *cfg,
                            market_mqtt_report_cb_t on_report,
                            market_mqtt_wake_cb_t on_wake,
                            void *user_data);
void market_mqtt_stop(void);

#ifdef __cplusplus
}
#endif
