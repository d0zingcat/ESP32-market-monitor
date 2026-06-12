#include "market_mqtt.h"

#include <stdlib.h>
#include <string.h>

#include "mqtt_client.h"
#include "esp_crt_bundle.h"
#include "esp_log.h"

static const char *TAG = "market_mqtt";

static esp_mqtt_client_handle_t s_client = NULL;
static market_mqtt_report_cb_t  s_cb = NULL;
static market_mqtt_wake_cb_t    s_wake_cb = NULL;
static void                    *s_user_data = NULL;
static char                    *s_topic = NULL;
static char                    *s_wake_topic = NULL;

static bool topic_matches(const char *topic, int topic_len, const char *expected)
{
    if (!expected || !expected[0] || topic_len <= 0) {
        return false;
    }
    size_t elen = strlen(expected);
    return (size_t) topic_len == elen && memcmp(topic, expected, elen) == 0;
}

static void mqtt_event_handler(void *handler_args, esp_event_base_t base,
                               int32_t event_id, void *event_data)
{
    (void)handler_args;
    (void)base;
    esp_mqtt_event_handle_t event = (esp_mqtt_event_handle_t)event_data;

    switch ((esp_mqtt_event_id_t)event_id) {
    case MQTT_EVENT_CONNECTED:
        ESP_LOGI(TAG, "connected, subscribe %s", s_topic ? s_topic : "?");
        if (s_topic) {
            esp_mqtt_client_subscribe(s_client, s_topic, 1);
        }
        if (s_wake_topic) {
            ESP_LOGI(TAG, "subscribe wake %s", s_wake_topic);
            esp_mqtt_client_subscribe(s_client, s_wake_topic, 1);
        }
        break;
    case MQTT_EVENT_DATA: {
        if (topic_matches(event->topic, event->topic_len, s_wake_topic)) {
            if (s_wake_cb) {
                s_wake_cb(event->data, (size_t) event->data_len, s_user_data);
            }
            break;
        }
        market_report_t rep;
        if (market_parse_json(event->data, (size_t)event->data_len, &rep) == ESP_OK && s_cb) {
            s_cb(&rep, s_user_data);
        } else {
            ESP_LOGW(TAG, "parse failed, len=%d", event->data_len);
        }
        break;
    }
    case MQTT_EVENT_DISCONNECTED:
        ESP_LOGW(TAG, "disconnected");
        break;
    case MQTT_EVENT_ERROR:
        if (event->error_handle) {
            ESP_LOGE(TAG, "error type=%d tls=%d esp=%d sock=%d",
                     event->error_handle->error_type,
                     event->error_handle->esp_tls_last_esp_err,
                     event->error_handle->esp_tls_stack_err,
                     event->error_handle->esp_transport_sock_errno);
        }
        break;
    default:
        break;
    }
}

esp_err_t market_mqtt_start(const market_mqtt_cfg_t *cfg,
                            market_mqtt_report_cb_t on_report,
                            market_mqtt_wake_cb_t on_wake,
                            void *user_data)
{
    if (!cfg || !cfg->uri || !cfg->topic) return ESP_ERR_INVALID_ARG;

    s_cb = on_report;
    s_wake_cb = on_wake;
    s_user_data = user_data;

    if (s_topic) {
        free(s_topic);
        s_topic = NULL;
    }
    s_topic = strdup(cfg->topic);
    if (!s_topic) return ESP_ERR_NO_MEM;

    if (s_wake_topic) {
        free(s_wake_topic);
        s_wake_topic = NULL;
    }
    if (cfg->wake_topic && cfg->wake_topic[0]) {
        s_wake_topic = strdup(cfg->wake_topic);
        if (!s_wake_topic) {
            free(s_topic);
            s_topic = NULL;
            return ESP_ERR_NO_MEM;
        }
    }

    esp_mqtt_client_config_t mqtt_cfg = {
        .broker.address.uri = cfg->uri,
        .credentials.username = cfg->username,
        .credentials.authentication.password = cfg->password,
        .buffer.size = 8192,
        .network.reconnect_timeout_ms = 30000,
        .network.timeout_ms = 20000,
    };
    if (cfg->ca_cert_pem && cfg->ca_cert_pem[0]) {
        mqtt_cfg.broker.verification.certificate = cfg->ca_cert_pem;
    } else if (cfg->uri && strncmp(cfg->uri, "mqtts://", 8) == 0) {
        mqtt_cfg.broker.verification.crt_bundle_attach = esp_crt_bundle_attach;
    }

    s_client = esp_mqtt_client_init(&mqtt_cfg);
    if (!s_client) {
        free(s_topic);
        s_topic = NULL;
        return ESP_ERR_NO_MEM;
    }

    esp_mqtt_client_register_event(s_client, ESP_EVENT_ANY_ID, mqtt_event_handler, NULL);
    return esp_mqtt_client_start(s_client);
}

void market_mqtt_stop(void)
{
    if (s_client) {
        esp_mqtt_client_stop(s_client);
        esp_mqtt_client_destroy(s_client);
        s_client = NULL;
    }
    if (s_topic) {
        free(s_topic);
        s_topic = NULL;
    }
    if (s_wake_topic) {
        free(s_wake_topic);
        s_wake_topic = NULL;
    }
}
