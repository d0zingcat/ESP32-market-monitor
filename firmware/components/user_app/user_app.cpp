#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <esp_log.h>

#include "user_app.h"
#include "wifi_app.h"
#include "ntp.h"
#include "shtc3.h"
#include "usage_client.h"
#include "market_mqtt.h"
#include "lan_wake.h"
#include "ui_app.h"
#include "lvgl_bsp.h"

static const char *TAG = "user_app";

#define NUM_PAGES 3

typedef struct {
    char url[160];
    char token[80];
    char host_header[96];
    int  poll_sec;
} poll_cfg_t;

static market_report_t s_last_report;
static bool            s_have_report = false;
static int             s_page        = 0;

static void apply_report(const market_report_t *rep)
{
    s_last_report = *rep;
    s_have_report = true;
    ui_app_set_page(s_page, &s_last_report);
    ui_app_set_weather(&s_last_report);
}

static void on_mqtt_report(const market_report_t *rep, void *user_data)
{
    (void)user_data;
    if (Lvgl_lock(-1)) {
        apply_report(rep);
        Lvgl_unlock();
    }
}

static void on_mqtt_wake(const char *payload, size_t len, void *user_data)
{
    (void)user_data;
    ESP_LOGI(TAG, "wake mqtt trigger len=%u", (unsigned) len);
    lan_wake_request(payload, len);
}

static void clock_task(void *arg)
{
    (void) arg;
    for (;;) {
        char hm[8];
        ntp_now_hm(hm, sizeof(hm));
        float t = 0, h = 0;
        bool ok = (shtc3_read(&t, &h) == ESP_OK);
        s_page = (s_page + 1) % NUM_PAGES;
        if (Lvgl_lock(-1)) {
            ui_app_set_time(hm);
            ui_app_set_env(t, h, ok);
            if (s_have_report)
                ui_app_set_page(s_page, &s_last_report);
            Lvgl_unlock();
        }
        vTaskDelay(pdMS_TO_TICKS(10000));
    }
}

static void usage_poll_task(void *arg)
{
    poll_cfg_t *cfg = (poll_cfg_t *) arg;
    ESP_LOGI(TAG, "HTTP poll url=%s host=%s interval=%ds",
             cfg->url, cfg->host_header[0] ? cfg->host_header : "-", cfg->poll_sec);
    for (;;) {
        market_report_t rep;
        esp_err_t err = usage_client_fetch(cfg->url, cfg->token, cfg->host_header, &rep);
        if (Lvgl_lock(-1)) {
            if (err == ESP_OK) {
                apply_report(&rep);
            } else {
                ESP_LOGW(TAG, "fetch failed: %s", esp_err_to_name(err));
                ui_app_mark_stale();
            }
            Lvgl_unlock();
        }
        vTaskDelay(pdMS_TO_TICKS(cfg->poll_sec * 1000));
    }
}

void UserApp_AppInit(const char *ssid, const char *password)
{
    ESP_LOGI(TAG, "connecting to '%s' ...", ssid);
    wifi_app_connect_blocking(ssid, password);
    ntp_start();
    if (shtc3_init() != ESP_OK) ESP_LOGW(TAG, "shtc3 init failed");
}

void UserApp_UiInit(void)
{
    ui_app_init();
}

void UserApp_TaskInit(const user_app_cfg_t *cfg)
{
    xTaskCreatePinnedToCore(clock_task, "clock", 4 * 1024, NULL, 3, NULL, 1);

    if (cfg && cfg->data_mode && strcmp(cfg->data_mode, "mqtt") == 0) {
        market_mqtt_cfg_t mc = {
            .uri         = cfg->mqtt_uri,
            .username    = cfg->mqtt_user,
            .password    = cfg->mqtt_pass,
            .topic       = cfg->mqtt_topic,
            .wake_topic  = cfg->mqtt_wake_topic,
            .ca_cert_pem = cfg->mqtt_ca_cert,
        };
        ESP_LOGI(TAG, "MQTT mode uri=%s topic=%s wake=%s",
                 mc.uri, mc.topic, mc.wake_topic ? mc.wake_topic : "-");
        ESP_ERROR_CHECK(market_mqtt_start(&mc, on_mqtt_report, on_mqtt_wake, NULL));
        return;
    }

    poll_cfg_t *pcfg = (poll_cfg_t *) calloc(1, sizeof(*pcfg));
    strncpy(pcfg->url, cfg->bridge_url, sizeof(pcfg->url) - 1);
    if (cfg->token) strncpy(pcfg->token, cfg->token, sizeof(pcfg->token) - 1);
    if (cfg->host_header) strncpy(pcfg->host_header, cfg->host_header, sizeof(pcfg->host_header) - 1);
    pcfg->poll_sec = cfg->poll_sec > 0 ? cfg->poll_sec : 30;
    ESP_LOGI(TAG, "HTTP mode url=%s interval=%ds", pcfg->url, pcfg->poll_sec);
    xTaskCreatePinnedToCore(usage_poll_task, "usage_poll", 6 * 1024, pcfg, 4, NULL, 1);
}
