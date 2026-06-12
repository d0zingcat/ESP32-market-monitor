idf_component_register(
    SRCS "lan_wake.c"
    INCLUDE_DIRS "./"
    PRIV_REQUIRES esp_netif lwip json freertos
)
