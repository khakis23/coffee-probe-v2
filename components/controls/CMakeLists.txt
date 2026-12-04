idf_component_register(
    SRCS "controls.cpp"
    INCLUDE_DIRS "include"
    REQUIRES core esp_common
    PRIV_REQUIRES board esp_adc esp_driver_gpio log
)
