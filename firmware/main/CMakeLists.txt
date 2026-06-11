idf_component_register(
    SRCS "main.cpp"
    INCLUDE_DIRS "./"
    PRIV_REQUIRES port_bsp app_bsp user_app lan_wake nvs_flash
)
