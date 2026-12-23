idf_component_register(
    SRCS "main.cpp" "battery_ble.cpp" "battery_discovery.cpp" "battery_diagnostics.cpp" "redodo_protocol.cpp" "wifi_network.cpp" "monitor_core.cpp" "monitor_storage.cpp" "monitor_service.cpp" "monitor_json.cpp" "web_server.cpp" "ota_service.cpp" "network_services.cpp"
    INCLUDE_DIRS "."
    PRIV_REQUIRES esp_driver_uart esp_system esp_timer esp_hw_support spi_flash esp_app_format esp_rom bt nvs_flash json esp_wifi esp_event esp_netif mbedtls esp_http_server esp_https_server app_update
    EMBED_TXTFILES "web/index.html" "web/app.js" "web/style.css"
    EMBED_FILES "web/favicon.ico"
)
