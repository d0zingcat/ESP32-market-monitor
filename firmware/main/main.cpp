// rlcd-dashboard top-level entry. Mirrors the vendor 09_LVGL_V9_Test
// main.cpp structure, but UserApp_* now owns our terminal-style UI and
// the market data task (HTTP poll or MQTT subscribe).

#include <stdio.h>
#include <freertos/FreeRTOS.h>
#include <esp_log.h>
#include "nvs_flash.h"

#include "display_bsp.h"
#include "lvgl_bsp.h"
#include "user_app.h"
#include "user_config.h"
#include "lan_wake.h"
#include "secrets.h"

#ifndef RLCD_DATA_MODE
#define RLCD_DATA_MODE "mqtt"
#endif
#ifndef RLCD_WAKE_DEFAULT_TARGET
#define RLCD_WAKE_DEFAULT_TARGET ""
#endif
#ifndef RLCD_MQTT_URI
#define RLCD_MQTT_URI ""
#endif
#ifndef RLCD_MQTT_USER
#define RLCD_MQTT_USER ""
#endif
#ifndef RLCD_MQTT_PASS
#define RLCD_MQTT_PASS ""
#endif
#ifndef RLCD_MQTT_TOPIC
#define RLCD_MQTT_TOPIC "rlcd/market/report"
#endif
#ifndef RLCD_MQTT_WAKE_TOPIC
#define RLCD_MQTT_WAKE_TOPIC "rlcd/wake/trigger"
#endif
#ifndef RLCD_MQTT_CA_CERT
#define RLCD_MQTT_CA_CERT ""
#endif

DisplayPort RlcdPort(RLCD_MOSI_PIN, RLCD_SCK_PIN, RLCD_DC_PIN, RLCD_CS_PIN, RLCD_RST_PIN, LCD_WIDTH, LCD_HEIGHT);

static void Lvgl_FlushCallback(lv_display_t *drv, const lv_area_t *area, uint8_t *color_map)
{
    uint16_t *buffer = (uint16_t *) color_map;
    for (int y = area->y1; y <= area->y2; y++) {
        for (int x = area->x1; x <= area->x2; x++) {
            uint8_t color = (*buffer < 0x7fff) ? ColorBlack : ColorWhite;
            RlcdPort.RLCD_SetPixel(x, y, color);
            buffer++;
        }
    }
    RlcdPort.RLCD_Display();
    lv_disp_flush_ready(drv);
}

extern "C" void app_main(void)
{
    nvs_flash_init();

    RlcdPort.RLCD_Init();
    Lvgl_PortInit(LCD_WIDTH, LCD_HEIGHT, Lvgl_FlushCallback);
    if (Lvgl_lock(-1)) {
        UserApp_UiInit();
        Lvgl_unlock();
    }

    UserApp_AppInit(RLCD_WIFI_SSID, RLCD_WIFI_PASSWORD);

    lan_wake_set_default_target(RLCD_WAKE_DEFAULT_TARGET);

    user_app_cfg_t cfg = {
        .data_mode       = RLCD_DATA_MODE,
        .bridge_url      = "",
        .token           = "",
        .host_header     = "",
        .poll_sec        = 30,
        .mqtt_uri        = RLCD_MQTT_URI,
        .mqtt_user       = RLCD_MQTT_USER,
        .mqtt_pass       = RLCD_MQTT_PASS,
        .mqtt_topic      = RLCD_MQTT_TOPIC,
        .mqtt_wake_topic = RLCD_MQTT_WAKE_TOPIC,
        .mqtt_ca_cert    = RLCD_MQTT_CA_CERT,
    };
    UserApp_TaskInit(&cfg);
}
