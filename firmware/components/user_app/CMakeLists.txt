idf_component_register(
    SRCS "user_app.cpp"
    INCLUDE_DIRS "./"
    PRIV_REQUIRES net_app usage_client market_mqtt lan_wake ui_app app_bsp sensor
)
