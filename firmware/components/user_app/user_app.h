#pragma once

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char *data_mode;
    const char *bridge_url;
    const char *token;
    const char *host_header;
    int         poll_sec;
    const char *mqtt_uri;
    const char *mqtt_user;
    const char *mqtt_pass;
    const char *mqtt_topic;
    const char *mqtt_wake_topic;
    const char *mqtt_ca_cert;
} user_app_cfg_t;

void UserApp_AppInit(const char *ssid, const char *password);
void UserApp_UiInit(void);
void UserApp_TaskInit(const user_app_cfg_t *cfg);

#ifdef __cplusplus
}
#endif
