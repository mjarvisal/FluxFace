idf_component_register(SRCS "debug_log.c" "system.c" "countries.c" "sntp.c" "json.c" "init.c" "debug.c" "led.c" "main.c" "wifi.c" "rest_server.c" "prices.c" "config.c" "ota.c" "mutex.c" "network_diag.c"
                       PRIV_REQUIRES esp_wifi esp_http_server json nvs_flash lwip esp_http_client esp-tls app_update esp_https_ota heap
                       INCLUDE_DIRS ".")

set(WEB_SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../www")
file(GLOB_RECURSE web_files CONFIGURE_DEPENDS "${WEB_SRC_DIR}/*")
set(web_source "${CMAKE_CURRENT_BINARY_DIR}/web_assets.c")
idf_build_get_property(python PYTHON)
add_custom_command(OUTPUT "${web_source}"
    COMMAND "${python}" "${CMAKE_CURRENT_SOURCE_DIR}/embed_web.py" "${web_source}" "${WEB_SRC_DIR}" ${web_files}
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/embed_web.py" ${web_files}
    VERBATIM)
target_sources(${COMPONENT_LIB} PRIVATE "${web_source}")
