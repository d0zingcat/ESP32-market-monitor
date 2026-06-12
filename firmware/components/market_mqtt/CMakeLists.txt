idf_component_register(
    SRCS "market_mqtt.c"
    INCLUDE_DIRS "./"
    PRIV_REQUIRES mqtt market_parse mbedtls
)
