idf_component_register(
    SRCS "main.c"
    INCLUDE_DIRS "."
    REQUIRES soes driver esp_eth esp_event esp_netif freertos
)
