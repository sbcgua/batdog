idf_component_register(
    SRCS "main.cpp"
    INCLUDE_DIRS "."
    PRIV_REQUIRES esp_driver_uart esp_system esp_timer esp_hw_support spi_flash esp_app_format
)
