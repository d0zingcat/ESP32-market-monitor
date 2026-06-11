#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stddef.h>

// Default target when MQTT wake payload is empty (e.g. your Mac IP).
void lan_wake_set_default_target(const char *ip);

// Queue a wake job (copies payload). Safe to call from MQTT callback.
void lan_wake_request(const char *payload, size_t len);

#ifdef __cplusplus
}
#endif
